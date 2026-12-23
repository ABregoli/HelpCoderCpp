'use strict';
// Prova l'estensione vera contro il programma vero: servono HELPCODER_HOME e un progetto aperto (HELPCODER_FILE dentro il progetto).
const assert = require('node:assert');
const fs = require('node:fs');
const Module = require('node:module');
const net = require('node:net');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { Client, defaultConnectionFile } = require('../client');

const until = async (f, ms = 15000) => { for (const end = Date.now() + ms; Date.now() < end;) { const v = f(); if (v) return v; await new Promise((r) => setTimeout(r, 20)); } throw new Error('tempo scaduto'); };

test('percorso del file di collegamento', () => {
  assert.equal(defaultConnectionFile({ HELPCODER_HOME: '/x' }), path.join('/x', 'editor.json'));
  assert.ok(defaultConnectionFile({ APPDATA: 'C:\\A' }, 'win32').endsWith(path.join('HelpCoderCpp', 'editor.json')));
});

test('riconoscimento e messaggi spezzati', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'hc-'));
  let hello;
  const server = net.createServer((s) => s.once('data', (d) => {
    hello = JSON.parse(d);
    s.write('{"type":"welc'); setTimeout(() => s.write('ome"}\n{"type":"suggestions","items":[]}\n'), 20);
  }));
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  fs.writeFileSync(path.join(dir, 'editor.json'), JSON.stringify({ port: server.address().port, token: 't' }));
  const got = [];
  const c = new Client({ connectionFile: path.join(dir, 'editor.json'), editor: 'prova', onMessage: (m) => got.push(m), onState() {} });
  c.connect();
  await until(() => got.length === 1);
  assert.deepEqual([hello.token, hello.protocol, got[0].type], ['t', 1, 'suggestions']);
  c.dispose(); server.close(); fs.rmSync(dir, { recursive: true });
});

test('estensione completa con il programma in esecuzione', { skip: !process.env.HELPCODER_FILE }, async () => {
  const file = process.env.HELPCODER_FILE;
  // Versione minima delle API di VS Code usate dall'estensione.
  const handlers = {};
  const on = (n) => (f) => { handlers[n] = f; return { dispose() {} }; };
  let lines, version = 1;
  const doc = {
    uri: { fsPath: file, scheme: 'file' }, languageId: 'cpp', getText: (r) => (r ? lines.slice(r.a, r.c + 1).join('\n').slice(r.b, r.c === r.a ? r.d : undefined) : lines.join('\n')), get version() { return version; }, get lineCount() { return lines.length; },
    lineAt: (i) => ({ text: lines[i], firstNonWhitespaceCharacterIndex: lines[i].search(/\S|$/), range: { end: { line: i, character: lines[i].length } } }), validateRange: (r) => r,
  };
  const shown = new Map();
  class Range { constructor(a, b, c, d) { Object.assign(this, { a, b, c, d }); } }
  const context_ = {};
  let ghosts = [];
  const editor = { document: doc, selection: { active: { line: 3 } }, setDecorations: (_, o) => { ghosts = o; } };
  const vscode = {
    DecorationRangeBehavior: { ClosedClosed: 1 }, ThemeColor: class { constructor(id) { this.id = id; } },
    MarkdownString: class { constructor() { this.value = ''; } appendText(t) { this.value += t; } appendMarkdown(t) { this.value += t; } },
    DiagnosticSeverity: { Error: 0, Warning: 1, Information: 2, Hint: 3 }, StatusBarAlignment: { Right: 2 }, version: 'prova', Range,
    Diagnostic: class { constructor(range, message, severity) { Object.assign(this, { range, message, severity }); } },
    WorkspaceEdit: class { replace(u, r, t) { this.e = [r, t]; } }, Uri: { file: (p) => ({ fsPath: p }) },
    InlineCompletionItem: class { constructor(insertText, range) { Object.assign(this, { insertText, range }); } },
    languages: { registerInlineCompletionItemProvider: (_, p) => { handlers.inline = p.provideInlineCompletionItems; return { dispose() {} }; }, createDiagnosticCollection: () => ({ set: (u, v) => shown.set(u.fsPath, v), delete: (u) => shown.delete(u.fsPath), clear: () => shown.clear(), dispose() {} }) },
    workspace: {
      textDocuments: [doc], getConfiguration: () => ({ get: (k) => (k === 'showDiagnostics' ? true : '') }), onDidOpenTextDocument: on('open'), onDidChangeTextDocument: on('change'), onDidCloseTextDocument: on('close'),
      applyEdit: async ({ e: [r, t] }) => { lines = (lines.slice(0, r.a).map((l) => l + '\n').join('') + t + lines.slice(r.c).join('\n')).split('\n'); version++; return true; },
    },
    window: { visibleTextEditors: [editor], activeTextEditor: editor, createTextEditorDecorationType: () => ({ dispose() {} }), onDidChangeVisibleTextEditors: on('visible'), createStatusBarItem: () => ({ show() {}, dispose() {} }), onDidChangeTextEditorSelection: on('sel'), onDidChangeActiveTextEditor: on('active'), showInformationMessage() {} },
    commands: { executeCommand: (_, k, v) => { context_[k] = v; }, registerCommand: (n, f) => { handlers[n] = f; return { dispose() {} }; } },
  };
  const load = Module._load;
  Module._load = (n, ...a) => (n === 'vscode' ? vscode : load(n, ...a));
  lines = 'void f() {\n    int* p = new int[4];\n    p[0] = 1;\n}\n'.split('\n');
  const context = { subscriptions: [] };
  require('../extension').activate(context);
  await until(() => shown.has(file));
  // Testo mai salvato su disco.
  lines.splice(3, 0, '    delete p;');
  version++;
  handlers.change({ document: doc, contentChanges: [{ range: { start: { line: 3 }, end: { line: 3 } }, text: '    delete p;\n' }] });
  const found = await until(() => (shown.get(file) || []).find((x) => x.code === 'delete-mismatch'));
  assert.equal(found.range.a, 3);
  assert.equal(found.severity, 0);
  // Testo semitrasparente sulla stessa riga: il documento cambia solo dopo il comando.
  const ghost = await until(() => ghosts.find((g) => g.renderOptions.after.contentText === '→ delete[] p;'));
  assert.equal(ghost.range.a, 3);
  assert.equal(ghost.renderOptions.after.color.id, 'editorGhostText.foreground');
  assert.match(ghost.hoverMessage.value, /helpcoder\.accept/);
  assert.equal(context_['helpcoder.onSuggestion'], true);
  assert.equal(lines[3], '    delete p;');
  handlers['helpcoder.accept']();
  await until(() => lines[3] === '    delete[] p;');
  handlers.close(doc);
  context.subscriptions.forEach((s) => s.dispose());
});

test('completamento al cursore', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'hc-'));
  const asked = [];
  const server = net.createServer((s) => s.on('data', (d) => String(d).trim().split('\n').map((l) => JSON.parse(l)).forEach((m) => {
    if (m.type === 'hello') s.write('{"type":"welcome"}\n');
    if (m.type === 'complete') { asked.push(m); if (m.id > 1) s.write(JSON.stringify({ type: 'completion', id: m.id, text: 'a, b' }) + '\n'); }
  })));
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  fs.writeFileSync(path.join(dir, 'editor.json'), JSON.stringify({ port: server.address().port, token: 't' }));
  const none = () => ({ dispose() {} });
  let provide, connected = false;
  class Range { constructor(a, b, c, d) { Object.assign(this, { a, b, c, d }); } }
  const lines = ['int x;', 'f();', ''];
  const doc = {
    uri: { fsPath: '/p/a.cpp', scheme: 'file' }, languageId: 'cpp', lineCount: lines.length, lineAt: (i) => ({ text: lines[i] }),
    getText: (r) => lines.slice(r.a, r.c + 1).map((l, i, v) => (i === v.length - 1 ? l.slice(0, r.d) : l)).join('\n').slice(r.b),
  };
  const vscode = {
    DecorationRangeBehavior: {}, DiagnosticSeverity: {}, StatusBarAlignment: {}, version: 'prova', Range,
    InlineCompletionItem: class { constructor(insertText, range) { Object.assign(this, { insertText, range }); } },
    languages: { registerInlineCompletionItemProvider: (_, p) => { provide = p.provideInlineCompletionItems; return none(); }, createDiagnosticCollection: () => ({ clear() {}, dispose() {} }) },
    workspace: { textDocuments: [], getConfiguration: () => ({ get: (k) => (k === 'connectionFile' ? path.join(dir, 'editor.json') : false) }), onDidOpenTextDocument: none, onDidChangeTextDocument: none, onDidCloseTextDocument: none },
    window: { visibleTextEditors: [], createTextEditorDecorationType: none, onDidChangeVisibleTextEditors: none, onDidChangeTextEditorSelection: none, onDidChangeActiveTextEditor: none, createStatusBarItem: () => ({ show() {}, dispose() {}, set text(t) { connected = t.includes('check'); } }) },
    commands: { executeCommand() {}, registerCommand: none },
  };
  const load = Module._load;
  Module._load = (n, ...a) => (n === 'vscode' ? vscode : load(n, ...a));
  delete require.cache[require.resolve('../extension')];
  const context = { subscriptions: [] };
  require('../extension').activate(context);
  await until(() => connected);
  const live = { isCancellationRequested: false, onCancellationRequested() {} };
  // La prima richiesta resta senza risposta: la seconda la sostituisce.
  const first = provide(doc, { line: 1, character: 2 }, {}, live);
  await until(() => asked.length === 1);
  const [item] = await provide(doc, { line: 1, character: 2 }, {}, live);
  assert.equal(item.insertText, 'a, b');
  assert.equal(await first, undefined);
  assert.deepEqual([asked[1].before, asked[1].after], ['int x;\nf(', ');\n']);
  assert.equal(await provide(doc, { line: 1, character: 0 }, {}, live), undefined, 'in mezzo al codice non propone nulla');
  assert.equal(asked.length, 2);
  context.subscriptions.forEach((s) => s.dispose());
  Module._load = load;
  server.close(); fs.rmSync(dir, { recursive: true });
});
