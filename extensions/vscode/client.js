'use strict';
// Protocollo di HelpCoderCpp (docs/PROTOCOLLO_EDITOR.md), senza dipendenze da VS Code.
const fs = require('fs');
const net = require('net');
const os = require('os');
const path = require('path');

const PROTOCOL = 1;

function defaultConnectionFile(env = process.env, platform = process.platform) {
  if (env.HELPCODER_HOME) return path.join(env.HELPCODER_HOME, 'editor.json');
  const base = platform === 'win32' ? env.APPDATA || path.join(os.homedir(), 'AppData', 'Roaming') : env.XDG_CONFIG_HOME || path.join(os.homedir(), '.config');
  return path.join(base, 'HelpCoderCpp', 'editor.json');
}

/** Collegamento con riconnessione automatica. Il codice va solo a 127.0.0.1. */
class Client {
  /** @param {{connectionFile: string, editor: string, onMessage: (m: object) => void, onState: (connected: boolean) => void}} options */
  constructor(options) {
    this.options = options;
    this.socket = null;
    this.connected = false;
    this.disposed = false;
    this.delay = 1000;
    this.timer = null;
  }

  connect() {
    if (this.disposed || this.socket) return;
    let info;
    try {
      info = JSON.parse(fs.readFileSync(this.options.connectionFile, 'utf8'));
    } catch {
      this.retry();
      return;
    }
    const socket = net.createConnection({ host: '127.0.0.1', port: info.port });
    this.socket = socket;
    socket.setEncoding('utf8');
    let pending = '';
    socket.on('connect', () => this.write({ type: 'hello', protocol: PROTOCOL, token: info.token, editor: this.options.editor }));
    socket.on('data', (chunk) => {
      pending += chunk;
      let end;
      while ((end = pending.indexOf('\n')) >= 0) {
        const line = pending.slice(0, end);
        pending = pending.slice(end + 1);
        let message;
        try { message = JSON.parse(line); } catch { socket.destroy(); return; }
        if (message.type === 'welcome') {
          this.connected = true;
          this.delay = 1000;
          this.options.onState(true);
        } else if (this.connected) this.options.onMessage(message);
      }
    });
    socket.on('error', () => {});
    socket.on('close', () => {
      const was = this.connected;
      this.socket = null;
      this.connected = false;
      if (was) this.options.onState(false);
      this.retry();
    });
  }

  retry() {
    if (this.disposed || this.timer) return;
    this.timer = setTimeout(() => { this.timer = null; this.connect(); }, this.delay);
    this.delay = Math.min(this.delay * 2, 30000);
  }

  reconnect() {
    this.delay = 1000;
    clearTimeout(this.timer);
    this.timer = null;
    if (this.socket) this.socket.destroy(); else this.connect();
  }

  write(message) { if (this.socket) this.socket.write(JSON.stringify(message) + '\n'); }
  send(message) { if (this.connected) this.write(message); }

  dispose() {
    this.disposed = true;
    clearTimeout(this.timer);
    if (this.socket) this.socket.destroy();
  }
}

module.exports = { Client, defaultConnectionFile, PROTOCOL };
