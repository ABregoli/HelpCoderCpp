'use strict';
// Fa le veci di HelpCoderCpp nella prova dentro Visual Studio: stesso protocollo, completamenti prestabiliti.
// Uso: node programma.js <cartella dati>. I messaggi ricevuti finiscono in <cartella dati>/messaggi.jsonl.
const fs = require('node:fs');
const net = require('node:net');
const path = require('node:path');

const dir = process.argv[2];
fs.mkdirSync(dir, { recursive: true });
const log = path.join(dir, 'messaggi.jsonl');
fs.writeFileSync(log, '');

const propose = (before) => {
  if (before.endsWith('somma(')) return 'uno, due';
  if (/totale\(\) \{\s*$/.test(before)) return 'int parziale = 1;\nparziale += 2;\nreturn parziale;';
  return '';
};

const server = net.createServer((socket) => {
  const send = (m) => socket.write(JSON.stringify(m) + '\n');
  let pending = '';
  socket.setEncoding('utf8');
  socket.on('error', () => {});
  socket.on('data', (chunk) => {
    pending += chunk;
    for (let end; (end = pending.indexOf('\n')) >= 0;) {
      const m = JSON.parse(pending.slice(0, end));
      pending = pending.slice(end + 1);
      const text = m.type === 'complete' ? propose(m.before) : undefined;
      fs.appendFileSync(log, JSON.stringify({ ...m, token: undefined, proposed: text }) + '\n');
      if (m.type === 'hello') send({ type: 'welcome', protocol: 1, project: '' });
      if (text !== undefined) send({ type: 'completion', id: m.id, text });
    }
  });
});
server.listen(0, '127.0.0.1', () => fs.writeFileSync(path.join(dir, 'editor.json'), JSON.stringify({ protocol: 1, port: server.address().port, token: 'prova' })));
