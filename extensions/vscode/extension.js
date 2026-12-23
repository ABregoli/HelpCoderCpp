'use strict';
const vscode = require('vscode');
const { Client, defaultConnectionFile } = require('./client');

const SEVERITY = {
  critical: vscode.DiagnosticSeverity.Error,
  error: vscode.DiagnosticSeverity.Error,
  warning: vscode.DiagnosticSeverity.Warning,
  improvement: vscode.DiagnosticSeverity.Information,
  info: vscode.DiagnosticSeverity.Hint,
};

const isCpp = (d) => d && d.uri.scheme === 'file' && (d.languageId === 'cpp' || d.languageId === 'c');
const config = () => vscode.workspace.getConfiguration('helpcoder');

function activate(context) {
  const diagnostics = vscode.languages.createDiagnosticCollection('helpcoder');
  const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 50);
  status.command = 'helpcoder.analyze';
  const timers = new Map(); // percorso -> invio rimandato

  const cursorLine = (d) => {
    const e = vscode.window.visibleTextEditors.find((x) => x.document === d);
    return e ? e.selection.active.line + 1 : 0;
  };
  const sendBuffer = (d) => {
    clearTimeout(timers.get(d.uri.fsPath));
    timers.delete(d.uri.fsPath);
    client.send({ type: 'buffer', path: d.uri.fsPath, text: d.getText(), version: d.version, cursorLine: cursorLine(d) });
  };
  const showState = (on) => {
    status.text = on ? '$(check) HelpCoder' : '$(debug-disconnect) HelpCoder';
    status.tooltip = on ? 'Collegato. Clic: analizza il file corrente' : 'HelpCoderCpp non è in esecuzione';
    status.show();
  };

  // Suggerimenti semitrasparenti a fine riga: percorso -> testi ricevuti dal programma.
  const inlined = new Map();
  const ghostStyle = vscode.window.createTextEditorDecorationType({ rangeBehavior: vscode.DecorationRangeBehavior.ClosedClosed });
  const link = (title, command, d, t) => `[${title}](command:helpcoder.${command}?${encodeURIComponent(JSON.stringify([d.uri.fsPath, t.id]))})`;
  const drawInline = (d) => {
    const texts = (inlined.get(d.uri.fsPath) || []).filter((t) => t.line >= 1 && t.line <= d.lineCount);
    const options = texts.map((t) => {
      const end = d.lineAt(t.line - 1).range.end;
      const hover = new vscode.MarkdownString(undefined, true);
      hover.isTrusted = { enabledCommands: ['helpcoder.accept', 'helpcoder.review', 'helpcoder.dismiss'] };
      hover.appendText(t.text);
      hover.appendMarkdown(`\n\n${t.complete ? link('Accetta', 'accept', d, t) : link('Apri il confronto', 'review', d, t)} · ${link('Rifiuta', 'dismiss', d, t)}`);
      return {
        range: new vscode.Range(t.line - 1, 0, t.line - 1, end.character),
        hoverMessage: hover,
        renderOptions: { after: { contentText: t.text, margin: '0 0 0 3ch', fontStyle: 'italic', color: new vscode.ThemeColor('editorGhostText.foreground') } },
      };
    });
    vscode.window.visibleTextEditors.filter((e) => e.document === d).forEach((e) => e.setDecorations(ghostStyle, options));
  };
  const drawAll = () => vscode.window.visibleTextEditors.forEach((e) => { if (isCpp(e.document)) drawInline(e.document); });
  /** Invia il comando per il suggerimento indicato o, da tastiera, per quello sulla riga del cursore. */
  const act = (type) => (file, id) => {
    const e = vscode.window.activeTextEditor;
    const d = file ? vscode.workspace.textDocuments.find((x) => x.uri.fsPath === file) : e?.document;
    const texts = d && inlined.get(d.uri.fsPath);
    const t = texts && texts.find((x) => (id === undefined ? x.line === e.selection.active.line + 1 : x.id === id));
    if (!t) return;
    // Una modifica che non si vede per intero passa sempre dal confronto.
    client.send({ type: type === 'accept' && !t.complete ? 'review' : type, path: d.uri.fsPath, id: t.id, version: d.version });
  };
  const updateContext = () => {
    const e = vscode.window.activeTextEditor;
    const here = e && (inlined.get(e.document.uri.fsPath) || []).some((t) => t.line === e.selection.active.line + 1);
    vscode.commands.executeCommand('setContext', 'helpcoder.onSuggestion', Boolean(here));
  };
  /** Le righe modificate perdono il testo, quelle successive si spostano: i nuovi suggerimenti arrivano dopo l'analisi. */
  const shiftInline = (d, changes) => {
    let texts = inlined.get(d.uri.fsPath);
    if (!texts || texts.length === 0) return;
    for (const c of changes) {
      const first = c.range.start.line + 1, last = c.range.end.line + 1;
      const delta = c.text.split('\n').length - 1 - (last - first);
      texts = texts.filter((t) => t.line < first || t.line > last).map((t) => (t.line > last ? { ...t, line: t.line + delta } : t));
    }
    inlined.set(d.uri.fsPath, texts);
    drawInline(d);
    updateContext();
  };

  const applyEdit = async (m) => {
    const reply = (ok, error = '') => client.send({ type: 'editResult', id: m.id, ok, error });
    const d = vscode.workspace.textDocuments.find((x) => x.uri.fsPath === m.path);
    if (!d) return reply(false, 'documento chiuso');
    if (d.version !== m.version) return reply(false, 'il testo è cambiato nel frattempo');
    const edit = new vscode.WorkspaceEdit();
    // endLine può indicare la riga dopo l'ultima: validateRange la riporta alla fine del documento.
    edit.replace(d.uri, d.validateRange(new vscode.Range(m.startLine, 0, m.endLine, 0)), m.text);
    try {
      const ok = await vscode.workspace.applyEdit(edit);
      if (ok) sendBuffer(d); // la nuova versione arriva prima della conferma
      reply(ok, ok ? '' : 'modifica rifiutata da VS Code');
    } catch (e) {
      reply(false, String(e));
    }
  };

  const showSuggestions = (m) => {
    const uri = vscode.Uri.file(m.path);
    const d = vscode.workspace.textDocuments.find((x) => x.uri.fsPath === m.path);
    inlined.set(m.path, d ? m.inline || [] : []);
    if (d) drawInline(d);
    updateContext();
    if (!d || !config().get('showDiagnostics')) { diagnostics.delete(uri); return; }
    diagnostics.set(uri, m.items.map((s) => {
      const line = Math.min(Math.max(s.line - 1, 0), d.lineCount - 1);
      const text = d.lineAt(line);
      const x = new vscode.Diagnostic(new vscode.Range(line, text.firstNonWhitespaceCharacterIndex, line, text.range.end.character), `${s.title}\n${s.description}`, SEVERITY[s.severity] ?? vscode.DiagnosticSeverity.Information);
      x.source = 'HelpCoder';
      x.code = s.rule;
      return x;
    }));
  };

  // Modalità "Realtime code": VS Code chiede come continuare, il programma risponde con il testo da mostrare al cursore.
  let lastRequest = 0;
  let answer = null; // riceve la risposta all'ultima richiesta
  const completion = async (d, position, _, token) => {
    const line = d.lineAt(position.line).text;
    if (!client.connected || !/^[\s)\]};,"'>]*$/.test(line.slice(position.character))) return undefined;
    await new Promise((r) => setTimeout(r, 180));
    if (token.isCancellationRequested) return undefined;
    // La prima riga inviata cambia ogni 50: così il modello rilegge poco testo a ogni richiesta.
    const first = Math.floor(Math.max(0, position.line - 100) / 50) * 50;
    const last = Math.min(d.lineCount - 1, position.line + 60);
    const id = ++lastRequest;
    const text = await new Promise((resolve) => {
      if (answer) answer.resolve('');
      answer = { id, resolve };
      token.onCancellationRequested(() => resolve(''));
      client.send({
        type: 'complete', id, path: d.uri.fsPath,
        before: d.getText(new vscode.Range(first, 0, position.line, position.character)),
        after: d.getText(new vscode.Range(position.line, position.character, last, d.lineAt(last).text.length)),
      });
    });
    return text ? [new vscode.InlineCompletionItem(text, new vscode.Range(position.line, position.character, position.line, position.character))] : undefined;
  };

  const client = new Client({
    connectionFile: config().get('connectionFile') || defaultConnectionFile(),
    editor: `VS Code ${vscode.version}`,
    onMessage: (m) => { if (m.type === 'applyEdit') applyEdit(m); else if (m.type === 'suggestions') showSuggestions(m); else if (m.type === 'completion' && answer && answer.id === m.id) answer.resolve(m.text); },
    onState: (on) => {
      showState(on);
      if (on) vscode.workspace.textDocuments.filter(isCpp).forEach(sendBuffer);
      else { if (answer) answer.resolve(''); diagnostics.clear(); inlined.clear(); drawAll(); updateContext(); }
    },
  });

  context.subscriptions.push(
    diagnostics, status, client, ghostStyle,
    { dispose: () => timers.forEach(clearTimeout) },
    vscode.languages.registerInlineCompletionItemProvider([{ scheme: 'file', language: 'cpp' }, { scheme: 'file', language: 'c' }], { provideInlineCompletionItems: completion }),
    vscode.workspace.onDidOpenTextDocument((d) => { if (isCpp(d)) sendBuffer(d); }),
    vscode.workspace.onDidChangeTextDocument((e) => {
      if (!isCpp(e.document) || e.contentChanges.length === 0) return;
      shiftInline(e.document, e.contentChanges);
      const key = e.document.uri.fsPath;
      if (!timers.has(key)) timers.set(key, setTimeout(() => sendBuffer(e.document), 120));
    }),
    vscode.workspace.onDidCloseTextDocument((d) => {
      if (!isCpp(d)) return;
      clearTimeout(timers.get(d.uri.fsPath));
      timers.delete(d.uri.fsPath);
      diagnostics.delete(d.uri);
      inlined.delete(d.uri.fsPath);
      client.send({ type: 'close', path: d.uri.fsPath });
    }),
    vscode.window.onDidChangeVisibleTextEditors(drawAll),
    vscode.window.onDidChangeTextEditorSelection((e) => {
      updateContext();
      if (isCpp(e.textEditor.document)) client.send({ type: 'cursor', path: e.textEditor.document.uri.fsPath, cursorLine: e.selections[0].active.line + 1 });
    }),
    vscode.window.onDidChangeActiveTextEditor((e) => {
      updateContext();
      if (e && isCpp(e.document)) client.send({ type: 'cursor', path: e.document.uri.fsPath, cursorLine: e.selection.active.line + 1 });
    }),
    vscode.commands.registerCommand('helpcoder.analyze', () => {
      const d = vscode.window.activeTextEditor?.document;
      if (!isCpp(d)) return;
      if (!client.connected) { vscode.window.showInformationMessage('HelpCoderCpp non è in esecuzione: avvialo e apri lo stesso progetto.'); return; }
      sendBuffer(d);
      client.send({ type: 'analyze', path: d.uri.fsPath });
    }),
    ...['accept', 'review', 'dismiss'].map((c) => vscode.commands.registerCommand(`helpcoder.${c}`, act(c))),
    vscode.commands.registerCommand('helpcoder.reconnect', () => client.reconnect()),
  );
  showState(false);
  client.connect();
}

module.exports = { activate, deactivate() {} };
