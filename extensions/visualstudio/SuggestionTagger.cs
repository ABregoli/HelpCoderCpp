using System;
using System.Collections.Generic;
using System.ComponentModel.Composition;
using System.Linq;
using Microsoft.VisualStudio.Text;
using Microsoft.VisualStudio.Text.Adornments;
using Microsoft.VisualStudio.Text.Editor;
using Microsoft.VisualStudio.Text.Tagging;
using Microsoft.VisualStudio.Utilities;
using Newtonsoft.Json.Linq;

namespace HelpCoder.VisualStudio
{
    /// <summary>Sottolinea nel codice le righe con suggerimenti.</summary>
    [Export(typeof(IViewTaggerProvider))]
    [ContentType("C/C++")]
    [TagType(typeof(IErrorTag))]
    [TextViewRole(PredefinedTextViewRoles.Document)]
    internal sealed class SuggestionTaggerProvider : IViewTaggerProvider
    {
        [Import] internal Connection Connection = null;
        [Import] internal ITextDocumentFactoryService Documents = null;

        public ITagger<T> CreateTagger<T>(ITextView view, ITextBuffer buffer) where T : ITag
        {
            if (view.TextBuffer != buffer || !Documents.TryGetTextDocument(view.TextDataModel.DocumentBuffer, out var file)) return null;
            return new SuggestionTagger(view, buffer, file.FilePath, Connection) as ITagger<T>;
        }
    }

    internal sealed class SuggestionTagger : ITagger<IErrorTag>
    {
        private sealed class Mark { public ITrackingSpan Span; public ErrorTag Tag; }
        private readonly ITextBuffer buffer;
        private readonly string path;
        private readonly Connection connection;
        private volatile List<Mark> marks = new List<Mark>();

        public event EventHandler<SnapshotSpanEventArgs> TagsChanged;

        public SuggestionTagger(ITextView view, ITextBuffer buffer, string path, Connection connection)
        {
            this.buffer = buffer;
            this.path = path;
            this.connection = connection;
            connection.Received += OnMessage;
            connection.StateChanged += OnState;
            view.Closed += (s, e) => { connection.Received -= OnMessage; connection.StateChanged -= OnState; };
        }

        private void OnState(bool on) { if (!on) Replace(new List<Mark>()); }

        private void OnMessage(JObject m)
        {
            if ((string)m["type"] != "suggestions" || !string.Equals((string)m["path"], path, StringComparison.OrdinalIgnoreCase)) return;
            var snapshot = buffer.CurrentSnapshot;
            var next = new List<Mark>();
            foreach (var s in m["items"])
            {
                var line = snapshot.GetLineFromLineNumber(Math.Min(Math.Max((int)s["line"] - 1, 0), snapshot.LineCount - 1));
                var text = line.GetText();
                var indent = text.Length - text.TrimStart().Length;
                var severity = (string)s["severity"];
                var type = severity == "error" || severity == "critical" ? PredefinedErrorTypeNames.SyntaxError : severity == "warning" ? PredefinedErrorTypeNames.Warning : PredefinedErrorTypeNames.HintedSuggestion;
                next.Add(new Mark
                {
                    Span = snapshot.CreateTrackingSpan(Span.FromBounds(line.Start.Position + indent, line.End.Position), SpanTrackingMode.EdgeExclusive),
                    Tag = new ErrorTag(type, "HelpCoder: " + (string)s["title"] + "\n" + (string)s["description"]),
                });
            }
            Replace(next);
        }

        private void Replace(List<Mark> next)
        {
            marks = next;
            var snapshot = buffer.CurrentSnapshot;
            TagsChanged?.Invoke(this, new SnapshotSpanEventArgs(new SnapshotSpan(snapshot, 0, snapshot.Length)));
        }

        public IEnumerable<ITagSpan<IErrorTag>> GetTags(NormalizedSnapshotSpanCollection spans)
        {
            if (spans.Count == 0) yield break;
            var snapshot = spans[0].Snapshot;
            foreach (var mark in marks)
            {
                var span = mark.Span.GetSpan(snapshot);
                if (span.Length > 0 && spans.Any(s => s.IntersectsWith(span))) yield return new TagSpan<IErrorTag>(span, mark.Tag);
            }
        }
    }
}
