using System;
using System.Collections.Generic;
using System.ComponentModel.Composition;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using Microsoft.VisualStudio.Shell;
using Microsoft.VisualStudio.Text;
using Microsoft.VisualStudio.Text.Editor;
using Microsoft.VisualStudio.Text.Formatting;
using Microsoft.VisualStudio.Utilities;
using Newtonsoft.Json.Linq;

namespace HelpCoder.VisualStudio
{
    internal static class InlineLayer
    {
        public const string Name = "HelpCoderInline";

        [Export(typeof(AdornmentLayerDefinition))]
        [Name(Name)]
        [Order(After = PredefinedAdornmentLayers.Text)]
        [TextViewRole(PredefinedTextViewRoles.Document)]
        internal static AdornmentLayerDefinition Definition = null;
    }

    /// <summary>Collega a ogni finestra di codice C++ i suggerimenti semitrasparenti e i relativi tasti.</summary>
    [Export(typeof(IWpfTextViewCreationListener))]
    [Export(typeof(IKeyProcessorProvider))]
    [Name("HelpCoder inline")]
    [Order(Before = "default")]
    [ContentType("C/C++")]
    [TextViewRole(PredefinedTextViewRoles.Document)]
    internal sealed class InlineSuggestionsProvider : IWpfTextViewCreationListener, IKeyProcessorProvider
    {
        [Import] internal Connection Connection = null;
        [Import] internal ITextDocumentFactoryService Documents = null;
        [Import] internal RealtimeCompletionProvider Realtime = null;

        public void TextViewCreated(IWpfTextView view) => For(view);
        public KeyProcessor GetAssociatedProcessor(IWpfTextView view) { var s = For(view); return s == null ? null : new Keys(s, Realtime.For(view)); }

        private InlineSuggestions For(IWpfTextView view)
        {
            if (!Documents.TryGetTextDocument(view.TextDataModel.DocumentBuffer, out var file)) return null;
            return view.Properties.GetOrCreateSingletonProperty(() => new InlineSuggestions(view, file.FilePath, Connection));
        }

        /// <summary>
        /// Ctrl+Alt+Invio accetta il completamento in corso, anche con l'elenco di IntelliSense aperto, o altrimenti il
        /// suggerimento sulla riga del cursore. Ctrl+Alt+Backspace rifiuta il suggerimento.
        /// </summary>
        private sealed class Keys : KeyProcessor
        {
            private readonly InlineSuggestions suggestions;
            private readonly RealtimeCompletion completion;
            public Keys(InlineSuggestions s, RealtimeCompletion c) { suggestions = s; completion = c; }
            public override void PreviewKeyDown(KeyEventArgs e)
            {
                if (Keyboard.Modifiers != (ModifierKeys.Control | ModifierKeys.Alt)) return;
                var key = e.Key == Key.System ? e.SystemKey : e.Key;
                if (key == Key.Enter) e.Handled = completion != null && completion.Accept() || suggestions.ActOnCaretLine(true);
                else if (key == Key.Back) e.Handled = suggestions.ActOnCaretLine(false);
            }
        }
    }

    /// <summary>
    /// Disegna a fine riga i testi inviati dal programma. Non fanno parte del documento: il file cambia solo dopo
    /// "Accetta", con la stessa verifica della versione usata per le modifiche approvate nella dashboard.
    /// </summary>
    internal sealed class InlineSuggestions
    {
        private sealed class Item { public long Id; public string Text; public bool Complete; public ITrackingSpan Line; }

        private readonly IWpfTextView view;
        private readonly string path;
        private readonly Connection connection;
        private readonly IAdornmentLayer layer;
        private List<Item> items = new List<Item>();

        public InlineSuggestions(IWpfTextView view, string path, Connection connection)
        {
            this.view = view;
            this.path = path;
            this.connection = connection;
            layer = view.GetAdornmentLayer(InlineLayer.Name);
            connection.Received += OnMessage;
            connection.StateChanged += OnState;
            view.LayoutChanged += OnLayout;
            view.TextBuffer.Changed += OnTextChanged;
            view.Closed += OnClosed;
        }

        private void OnClosed(object sender, EventArgs e)
        {
            connection.Received -= OnMessage;
            connection.StateChanged -= OnState;
            view.LayoutChanged -= OnLayout;
            view.TextBuffer.Changed -= OnTextChanged;
            view.Closed -= OnClosed;
        }

        private void OnState(bool on) { if (!on) Show(new JArray()); }

        private void OnMessage(JObject m)
        {
            if ((string)m["type"] != "suggestions" || !string.Equals((string)m["path"], path, StringComparison.OrdinalIgnoreCase)) return;
            Show(m["inline"] as JArray ?? new JArray());
        }

        // I messaggi arrivano da un thread in background: il disegno avviene sul thread dell'interfaccia.
        private void Show(JArray texts) => _ = ThreadHelper.JoinableTaskFactory.RunAsync(async () =>
        {
            await ThreadHelper.JoinableTaskFactory.SwitchToMainThreadAsync();
            if (view.IsClosed) return;
            var snapshot = view.TextSnapshot;
            items = texts.Where(t => (int)t["line"] >= 1 && (int)t["line"] <= snapshot.LineCount).Select(t => new Item
            {
                Id = (long)t["id"],
                Text = (string)t["text"],
                Complete = (bool)t["complete"],
                Line = snapshot.CreateTrackingSpan(snapshot.GetLineFromLineNumber((int)t["line"] - 1).Extent, SpanTrackingMode.EdgeInclusive),
            }).ToList();
            if (!view.InLayout) Redraw();  // altrimenti ci pensa LayoutChanged
        });

        private void OnTextChanged(object sender, TextContentChangedEventArgs e)
        {
            // Una riga modificata perde il suggerimento: quello nuovo arriva dopo l'analisi.
            items.RemoveAll(i => { var line = i.Line.GetSpan(e.After).Span; return e.Changes.Any(c => c.NewSpan.IntersectsWith(line)); });
        }

        private void OnLayout(object sender, TextViewLayoutChangedEventArgs e) => Redraw();

        private void Redraw()
        {
            layer.RemoveAllAdornments();
            if (view.IsClosed || view.TextViewLines == null) return;
            foreach (var item in items)
            {
                var end = item.Line.GetSpan(view.TextSnapshot).End;
                var line = view.TextViewLines.GetTextViewLineContainingBufferPosition(end);
                if (line == null || line.VisibilityState < VisibilityState.PartiallyVisible) continue;
                var element = CreateElement(item, line);
                Canvas.SetLeft(element, line.TextRight + 3 * view.FormattedLineSource.ColumnWidth);
                Canvas.SetTop(element, line.TextTop);
                layer.AddAdornment(AdornmentPositioningBehavior.TextRelative, line.Extent, null, element, null);
            }
        }

        private UIElement CreateElement(Item item, ITextViewLine line)
        {
            var properties = view.FormattedLineSource.DefaultTextProperties;
            var block = new TextBlock
            {
                FontFamily = properties.Typeface.FontFamily,
                FontSize = properties.FontRenderingEmSize,
                FontStyle = FontStyles.Italic,
                Foreground = properties.ForegroundBrush,
                Background = Brushes.Transparent,  // riceve il mouse anche fra una lettera e l'altra
                Opacity = 0.45,
                MaxHeight = line.TextHeight,
                Cursor = Cursors.Arrow,
            };
            block.Inlines.Add(new Run(item.Text));
            var actions = new System.Windows.Documents.Span();
            actions.Inlines.Add(new Run("   "));
            actions.Inlines.Add(Link(item.Complete ? "Accetta" : "Confronta", () => Send(item.Complete ? "accept" : "review", item)));
            actions.Inlines.Add(new Run("  "));
            actions.Inlines.Add(Link("Rifiuta", () => Send("dismiss", item)));
            block.MouseEnter += (s, e) => { block.Opacity = 0.9; if (actions.Parent == null) block.Inlines.Add(actions); };
            block.MouseLeave += (s, e) => { block.Opacity = 0.45; block.Inlines.Remove(actions); };
            return block;
        }

        private static Inline Link(string text, Action action)
        {
            var link = new Hyperlink(new Run(text));
            link.Click += (s, e) => { e.Handled = true; action(); };
            return link;
        }

        /// <summary>false se la riga del cursore non ha suggerimenti: il tasto resta all'editor.</summary>
        public bool ActOnCaretLine(bool accept)
        {
            var caret = view.Caret.Position.BufferPosition.GetContainingLine().LineNumber;
            var item = items.FirstOrDefault(i => i.Line.GetSpan(view.TextSnapshot).Start.GetContainingLine().LineNumber == caret);
            if (item == null) return false;
            Send(accept ? item.Complete ? "accept" : "review" : "dismiss", item);
            return true;
        }

        private void Send(string type, Item item)
        {
            // La versione dimostra che l'utente ha accettato proprio il testo che stava vedendo.
            var version = view.TextDataModel.DocumentBuffer.CurrentSnapshot.Version.VersionNumber;
            _ = Task.Run(() => connection.SendAsync(new JObject { ["type"] = type, ["path"] = path, ["id"] = item.Id, ["version"] = version }));
        }
    }
}
