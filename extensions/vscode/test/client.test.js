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
    uri: { fsPath: file, scheme: 'file' }, languageId: 'cpp', getText: () => lines.join('\n'), get version() { return version; }, get lineCount() { return lines.length; },
    lineAt: (i) => ({ firstNonWhitespaceCharacterIndex: lines[i].search(/\S|$/), range: { end: { character: lines[i].length } } }), validateRange: (r) => r,
  };
  const shown = new Map();
  class Range { constructor(a, b, c, d) { Object.assign(this, { a, b, c, d }); } }
  const vscode = {
    DiagnosticSeverity: { Error: 0, Warning: 1, Information: 2, Hint: 3 }, StatusBarAlignment: { Right: 2 }, version: 'prova', Range,
    Diagnostic: class { constructor(range, message, severity) { Object.assign(this, { range, message, severity }); } },
    WorkspaceEdit: class { replace(u, r, t) { this.e = [r, t]; } }, Uri: { file: (p) => ({ fsPath: p }) },
    languages: { createDiagnosticCollection: () => ({ set: (u, v) => shown.set(u.fsPath, v), delete: (u) => shown.delete(u.fsPath), clear: () => shown.clear(), dispose() {} }) },
    workspace: {
      textDocuments: [doc], getConfiguration: () => ({ get: (k) => (k === 'showDiagnostics' ? true : '') }), onDidOpenTextDocument: on('open'), onDidChangeTextDocument: on('change'), onDidCloseTextDocument: on('close'),
      applyEdit: async ({ e: [r, t] }) => { lines = (lines.slice(0, r.a).map((l) => l + '\n').join('') + t + lines.slice(r.c).join('\n')).split('\n'); version++; return true; },
    },
    window: { visibleTextEditors: [], createStatusBarItem: () => ({ show() {}, dispose() {} }), onDidChangeTextEditorSelection: on('sel'), onDidChangeActiveTextEditor: on('active'), showInformationMessage() {} },
    commands: { registerCommand: (n, f) => { handlers[n] = f; return { dispose() {} }; } },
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
  handlers.change({ document: doc, contentChanges: [1] });
  const found = await until(() => (shown.get(file) || []).find((x) => x.code === 'delete-mismatch'));
  assert.equal(found.range.a, 3);
  assert.equal(found.severity, 0);
  handlers.close(doc);
  context.subscriptions.forEach((s) => s.dispose());
});
