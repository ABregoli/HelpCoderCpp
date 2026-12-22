using System;
using System.Collections.Generic;
using System.ComponentModel.Composition;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.VisualStudio.Shell;
using Microsoft.VisualStudio.Text;
using Microsoft.VisualStudio.Text.Editor;
using Microsoft.VisualStudio.Utilities;
using Newtonsoft.Json.Linq;

namespace HelpCoder.VisualStudio
{
    /// <summary>Segue i documenti C++ aperti: contenuto non salvato, cursore e modifiche approvate nella dashboard.</summary>
    [Export(typeof(IWpfTextViewCreationListener))]
    [ContentType("C/C++")]
    [TextViewRole(PredefinedTextViewRoles.Document)]
    internal sealed class DocumentTracker : IWpfTextViewCreationListener
    {
        private sealed class Document { public ITextBuffer Buffer; public int Views; public int Line; public Timer Timer; }

        private readonly Connection connection;
        private readonly ITextDocumentFactoryService documents;
        private readonly Dictionary<string, Document> open = new Dictionary<string, Document>(StringComparer.OrdinalIgnoreCase);

        [ImportingConstructor]
        public DocumentTracker(Connection connection, ITextDocumentFactoryService documents)
        {
            this.connection = connection;
            this.documents = documents;
            connection.StateChanged += on => { if (on) SendAll(); };
            connection.Received += m => { if ((string)m["type"] == "applyEdit") _ = ThreadHelper.JoinableTaskFactory.RunAsync(() => ApplyEditAsync(m)); };
        }

        public void TextViewCreated(IWpfTextView view)
        {
            if (!documents.TryGetTextDocument(view.TextDataModel.DocumentBuffer, out var file)) return;
            var path = file.FilePath;
            Document d;
            lock (open)
            {
                if (!open.TryGetValue(path, out d))
                {
                    d = new Document { Buffer = view.TextDataModel.DocumentBuffer, Line = 1 };
                    d.Timer = new Timer(_ => Send(path), null, Timeout.Infinite, Timeout.Infinite);
                    open[path] = d;
                }
                d.Views++;
            }
            EventHandler<TextContentChangedEventArgs> changed = (s, e) => d.Timer.Change(120, Timeout.Infinite);
            EventHandler<CaretPositionChangedEventArgs> moved = (s, e) =>
            {
                d.Line = e.NewPosition.BufferPosition.GetContainingLine().LineNumber + 1;
                Post(new JObject { ["type"] = "cursor", ["path"] = path, ["cursorLine"] = d.Line });
            };
            EventHandler closed = null;
            closed = (s, e) =>
            {
                view.TextBuffer.Changed -= changed;
                view.Caret.PositionChanged -= moved;
                view.Closed -= closed;
                lock (open)
                {
                    if (--d.Views > 0) return;
                    d.Timer.Dispose();
                    open.Remove(path);
                }
                Post(new JObject { ["type"] = "close", ["path"] = path });
            };
            view.TextBuffer.Changed += changed;
            view.Caret.PositionChanged += moved;
            view.Closed += closed;
            Send(path);
        }

        private void Post(JObject m) => _ = Task.Run(() => connection.SendAsync(m));

        private void SendAll()
        {
            List<string> paths;
            lock (open) paths = open.Keys.ToList();
            foreach (var p in paths) Send(p);
        }

        private JObject BufferMessage(string path)
        {
            lock (open)
            {
                if (!open.TryGetValue(path, out var d)) return null;
                var snapshot = d.Buffer.CurrentSnapshot;  // immutabile: leggibile da ogni thread
                return new JObject { ["type"] = "buffer", ["path"] = path, ["text"] = snapshot.GetText(), ["version"] = snapshot.Version.VersionNumber, ["cursorLine"] = d.Line };
            }
        }

        private void Send(string path)
        {
            if (!connection.IsConnected) return;
            var m = BufferMessage(path);
            if (m != null) Post(m);
        }

        private async Task ApplyEditAsync(JObject m)
        {
            await ThreadHelper.JoinableTaskFactory.SwitchToMainThreadAsync();
            var path = (string)m["path"];
            string error = null;
            Document d;
            lock (open) open.TryGetValue(path, out d);
            if (d == null) error = "documento chiuso";
            else
            {
                var snapshot = d.Buffer.CurrentSnapshot;
                if (snapshot.Version.VersionNumber != (int)m["version"]) error = "il testo è cambiato nel frattempo";
                else
                {
                    int first = (int)m["startLine"], last = (int)m["endLine"];
                    var start = first < snapshot.LineCount ? snapshot.GetLineFromLineNumber(first).Start.Position : snapshot.Length;
                    var end = last < snapshot.LineCount ? snapshot.GetLineFromLineNumber(last).Start.Position : snapshot.Length;
                    using (var edit = d.Buffer.CreateEdit())
                    {
                        if (!edit.Replace(Span.FromBounds(start, end), (string)m["text"])) error = "zona protetta";
                        else if (edit.Apply() == snapshot) error = "modifica rifiutata da Visual Studio";
                    }
                }
            }
            // La nuova versione parte prima della conferma.
            if (error == null) await connection.SendAsync(BufferMessage(path));
            await connection.SendAsync(new JObject { ["type"] = "editResult", ["id"] = m["id"], ["ok"] = error == null, ["error"] = error ?? "" });
        }
    }
}
