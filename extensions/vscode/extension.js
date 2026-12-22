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

  const client = new Client({
    connectionFile: config().get('connectionFile') || defaultConnectionFile(),
    editor: `VS Code ${vscode.version}`,
    onMessage: (m) => { if (m.type === 'applyEdit') applyEdit(m); else if (m.type === 'suggestions') showSuggestions(m); },
    onState: (on) => {
      showState(on);
      if (on) vscode.workspace.textDocuments.filter(isCpp).forEach(sendBuffer);
      else diagnostics.clear();
    },
  });

  context.subscriptions.push(
    diagnostics, status, client,
    { dispose: () => timers.forEach(clearTimeout) },
    vscode.workspace.onDidOpenTextDocument((d) => { if (isCpp(d)) sendBuffer(d); }),
    vscode.workspace.onDidChangeTextDocument((e) => {
      if (!isCpp(e.document) || e.contentChanges.length === 0) return;
      const key = e.document.uri.fsPath;
      if (!timers.has(key)) timers.set(key, setTimeout(() => sendBuffer(e.document), 120));
    }),
    vscode.workspace.onDidCloseTextDocument((d) => {
      if (!isCpp(d)) return;
      clearTimeout(timers.get(d.uri.fsPath));
      timers.delete(d.uri.fsPath);
      diagnostics.delete(d.uri);
      client.send({ type: 'close', path: d.uri.fsPath });
    }),
    vscode.window.onDidChangeTextEditorSelection((e) => {
      if (isCpp(e.textEditor.document)) client.send({ type: 'cursor', path: e.textEditor.document.uri.fsPath, cursorLine: e.selections[0].active.line + 1 });
    }),
    vscode.window.onDidChangeActiveTextEditor((e) => {
      if (e && isCpp(e.document)) client.send({ type: 'cursor', path: e.document.uri.fsPath, cursorLine: e.selection.active.line + 1 });
    }),
    vscode.commands.registerCommand('helpcoder.analyze', () => {
      const d = vscode.window.activeTextEditor?.document;
      if (!isCpp(d)) return;
      if (!client.connected) { vscode.window.showInformationMessage('HelpCoderCpp non è in esecuzione: avvialo e apri lo stesso progetto.'); return; }
      sendBuffer(d);
      client.send({ type: 'analyze', path: d.uri.fsPath });
    }),
    vscode.commands.registerCommand('helpcoder.reconnect', () => client.reconnect()),
  );
  showState(false);
  client.connect();
}

module.exports = { activate, deactivate() {} };
