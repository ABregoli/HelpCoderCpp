using System;
using System.Collections.Generic;
using System.ComponentModel.Composition;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.VisualStudio;
using Microsoft.VisualStudio.Editor;
using Microsoft.VisualStudio.Language.Intellisense;
using Microsoft.VisualStudio.Language.Intellisense.AsyncCompletion;
using Microsoft.VisualStudio.OLE.Interop;
using Microsoft.VisualStudio.Shell;
using Microsoft.VisualStudio.Text;
using Microsoft.VisualStudio.Text.Editor;
using Microsoft.VisualStudio.Text.Editor.OptionsExtensionMethods;
using Microsoft.VisualStudio.Text.Formatting;
using Microsoft.VisualStudio.Text.Operations;
using Microsoft.VisualStudio.TextManager.Interop;
using Microsoft.VisualStudio.Utilities;
using Newtonsoft.Json.Linq;
using Span = Microsoft.VisualStudio.Text.Span;

namespace HelpCoder.VisualStudio
{
    /// <summary>Collega a ogni finestra di codice C++ la modalità "Realtime code".</summary>
    [Export(typeof(RealtimeCompletionProvider))]
    [Export(typeof(IWpfTextViewCreationListener))]
    [Export(typeof(IVsTextViewCreationListener))]
    [Export(typeof(ILineTransformSourceProvider))]
    [Name("HelpCoder realtime")]
    [ContentType("C/C++")]
    [TextViewRole(PredefinedTextViewRoles.Editable)]
    internal sealed class RealtimeCompletionProvider : IWpfTextViewCreationListener, IVsTextViewCreationListener, ILineTransformSourceProvider
    {
        public const string Layer = "HelpCoderRealtime";

        // Sopra il testo, perché copre ciò che segue il cursore, ma sotto il cursore.
        [Export(typeof(AdornmentLayerDefinition))]
        [Name(Layer)]
        [Order(After = PredefinedAdornmentLayers.Text, Before = PredefinedAdornmentLayers.Caret)]
        internal static AdornmentLayerDefinition Definition = null;

        [Import] internal Connection Connection = null;
        [Import] internal ITextDocumentFactoryService Documents = null;
        [Import] internal IVsEditorAdaptersFactoryService Adapters = null;
        [Import] internal IEditorOperationsFactoryService Operations = null;
        [Import] internal ICompletionBroker Popups = null;
        [Import] internal IAsyncCompletionBroker AsyncPopups = null;

        public void TextViewCreated(IWpfTextView view) => For(view);

        // Tab ed Esc in Visual Studio sono comandi, non tasti: si ricevono solo da qui.
        public void VsTextViewCreated(IVsTextView adapter)
        {
            var completion = For(Adapters.GetWpfTextView(adapter));
            if (completion != null) new KeyFilter(completion, this).Attach(adapter);
        }

        // Chiamata mentre la finestra è ancora in costruzione: la proposta si cerca solo quando serve.
        public ILineTransformSource Create(IWpfTextView view) => new Space(view);

        private sealed class Space : ILineTransformSource
        {
            private readonly IWpfTextView view;
            public Space(IWpfTextView view) { this.view = view; }
            public LineTransform GetLineTransform(ITextViewLine line, double y, ViewRelativePosition placement) =>
                view.Properties.TryGetProperty(typeof(RealtimeCompletion), out RealtimeCompletion c) ? c.Transform(line) : line.DefaultLineTransform;
        }

        internal RealtimeCompletion For(IWpfTextView view)
        {
            if (view == null || !view.Roles.Contains(PredefinedTextViewRoles.Document)) return null;
            if (!Documents.TryGetTextDocument(view.TextDataModel.DocumentBuffer, out var file)) return null;
            return view.Properties.GetOrCreateSingletonProperty(() => new RealtimeCompletion(view, file, Connection, Operations.GetEditorOperations(view)));
        }

        private sealed class KeyFilter : IOleCommandTarget
        {
            private readonly RealtimeCompletion completion;
            private readonly RealtimeCompletionProvider provider;
            private IOleCommandTarget next;

            public KeyFilter(RealtimeCompletion completion, RealtimeCompletionProvider provider) { this.completion = completion; this.provider = provider; }
            public void Attach(IVsTextView adapter) => ErrorHandler.ThrowOnFailure(adapter.AddCommandFilter(this, out next));

            public int QueryStatus(ref Guid group, uint count, OLECMD[] commands, IntPtr text)
            {
                ThreadHelper.ThrowIfNotOnUIThread();
                return next.QueryStatus(ref group, count, commands, text);
            }

            public int Exec(ref Guid group, uint id, uint options, IntPtr input, IntPtr output)
            {
                ThreadHelper.ThrowIfNotOnUIThread();
                // Con l'elenco di IntelliSense aperto Tab ed Esc riguardano quello.
                if (group == VSConstants.VSStd2K && completion.IsVisible && !PopupOpen())
                {
                    if (id == (uint)VSConstants.VSStd2KCmdID.TAB && completion.Accept()) return VSConstants.S_OK;
                    if (id == (uint)VSConstants.VSStd2KCmdID.CANCEL) { completion.Hide(); return VSConstants.S_OK; }
                }
                return next.Exec(ref group, id, options, input, output);
            }

            private bool PopupOpen() => provider.Popups.IsCompletionActive(completion.View) || provider.AsyncPopups.IsCompletionActive(completion.View);
        }
    }

    /// <summary>
    /// Mentre l'utente scrive chiede al programma come continuare e disegna la proposta nel punto del cursore, semitrasparente.
    /// Il documento cambia solo se l'utente la accetta. Tutti i metodi girano sul thread dell'interfaccia.
    /// </summary>
    internal sealed class RealtimeCompletion
    {
        private const int PauseMs = 180, LinesBefore = 100, LinesAfter = 60, LineStep = 50;

        private readonly ITextDocument file;
        private readonly Connection connection;
        private readonly IEditorOperations operations;
        private readonly IAdornmentLayer layer;
        private readonly DispatcherTimer pause;
        private long lastRequest;
        private ITextVersion requested;   // testo a cui si riferisce l'ultima richiesta
        private VirtualSnapshotPoint requestedAt;
        private string proposal = "";     // righe separate da '\n'
        private ITrackingPoint anchor;    // dove va inserita
        private bool changing;            // modifica fatta da qui

        public IWpfTextView View { get; }
        public bool IsVisible => proposal.Length > 0;

        public RealtimeCompletion(IWpfTextView view, ITextDocument file, Connection connection, IEditorOperations operations)
        {
            View = view;
            this.file = file;
            this.connection = connection;
            this.operations = operations;
            layer = view.GetAdornmentLayer(RealtimeCompletionProvider.Layer);
            pause = new DispatcherTimer(DispatcherPriority.Background, view.VisualElement.Dispatcher) { Interval = TimeSpan.FromMilliseconds(PauseMs) };
            pause.Tick += (s, e) => { pause.Stop(); Ask(); };
            connection.Received += OnMessage;
            view.TextBuffer.Changed += OnTextChanged;
            view.Caret.PositionChanged += OnCaretMoved;
            view.LayoutChanged += OnLayout;
            view.LostAggregateFocus += OnLostFocus;
            view.Closed += OnClosed;
        }

        private void OnClosed(object sender, EventArgs e)
        {
            pause.Stop();
            connection.Received -= OnMessage;
            View.TextBuffer.Changed -= OnTextChanged;
            View.Caret.PositionChanged -= OnCaretMoved;
            View.LayoutChanged -= OnLayout;
            View.LostAggregateFocus -= OnLostFocus;
            View.Closed -= OnClosed;
        }

        private void OnLostFocus(object sender, EventArgs e) => Hide();

        private void OnTextChanged(object sender, TextContentChangedEventArgs e)
        {
            requested = null;  // una risposta in arrivo non vale più
            // Chi scrive proprio le lettere proposte ne consuma la parte iniziale.
            if (IsVisible && !changing && e.Changes.Count == 1)
            {
                var c = e.Changes[0];
                var at = anchor.GetPosition(e.Before);
                if (c.OldLength == 0 && c.OldPosition == at && c.NewText.Length < proposal.Length && c.NewText.IndexOf('\n') < 0 && proposal.StartsWith(c.NewText, StringComparison.Ordinal))
                {
                    proposal = proposal.Substring(c.NewText.Length);
                    anchor = e.After.CreateTrackingPoint(at + c.NewText.Length, PointTrackingMode.Positive);
                    pause.Stop();
                    return;  // il disegno si aggiorna con LayoutChanged
                }
            }
            Forget();
            pause.Stop();
            if (connection.IsConnected && View.HasAggregateFocus) pause.Start();
        }

        private void OnCaretMoved(object sender, CaretPositionChangedEventArgs e)
        {
            if (IsVisible && !changing && e.NewPosition.BufferPosition != anchor.GetPoint(e.NewPosition.BufferPosition.Snapshot)) Hide();
        }

        /// <summary>Chiede una proposta per la posizione attuale del cursore, se ha senso.</summary>
        private void Ask()
        {
            if (View.IsClosed || !connection.IsConnected || !View.Selection.IsEmpty || View.Options.DoesViewProhibitUserInput()) return;
            var at = View.Caret.Position.VirtualBufferPosition;
            var snapshot = at.Position.Snapshot;
            var line = at.Position.GetContainingLine();
            if (!OnlyClosing(RestOfLine(at.Position))) return;
            // La prima riga inviata cambia ogni 50: così il modello rilegge poco testo a ogni richiesta.
            var first = Math.Max(0, line.LineNumber - LinesBefore) / LineStep * LineStep;
            var last = Math.Min(snapshot.LineCount - 1, line.LineNumber + LinesAfter);
            var start = snapshot.GetLineFromLineNumber(first).Start;
            var end = snapshot.GetLineFromLineNumber(last).End;
            requested = snapshot.Version;
            requestedAt = at;
            var message = new JObject
            {
                ["type"] = "complete", ["id"] = ++lastRequest, ["path"] = file.FilePath,
                ["before"] = snapshot.GetText(start, at.Position - start), ["after"] = snapshot.GetText(at.Position, end - at.Position),
            };
            _ = Task.Run(() => connection.SendAsync(message));
        }

        private static string RestOfLine(SnapshotPoint p) => p.Snapshot.GetText(Span.FromBounds(p, p.GetContainingLine().End));
        private static bool OnlyClosing(string rest) => rest.All(c => char.IsWhiteSpace(c) || ")]};,\"'>".IndexOf(c) >= 0);

        private void OnMessage(JObject m)
        {
            if ((string)m["type"] != "completion") return;
            var id = (long)m["id"];
            var text = (string)m["text"];
            _ = ThreadHelper.JoinableTaskFactory.RunAsync(async () =>
            {
                await ThreadHelper.JoinableTaskFactory.SwitchToMainThreadAsync();
                if (View.IsClosed || id != lastRequest || requested == null || string.IsNullOrEmpty(text)) return;
                var caret = View.Caret.Position.VirtualBufferPosition;
                if (requested != View.TextSnapshot.Version || caret != requestedAt || !View.HasAggregateFocus) return;
                proposal = text;
                anchor = View.TextSnapshot.CreateTrackingPoint(caret.Position, PointTrackingMode.Positive);
                Arrange();
            });
        }

        /// <summary>Toglie la proposta e lo spazio che occupava.</summary>
        public void Hide()
        {
            if (!IsVisible) return;
            var lines = proposal.IndexOf('\n') >= 0;
            var point = anchor;
            Forget();
            if (lines && !View.IsClosed) Arrange(point);
        }

        private void Forget()
        {
            proposal = "";
            anchor = null;
            layer.RemoveAllAdornments();
        }

        /// <summary>Inserisce la proposta. false se nel frattempo il cursore si è spostato.</summary>
        public bool Accept()
        {
            if (!IsVisible) return false;
            var caret = View.Caret.Position.VirtualBufferPosition;
            var at = caret.Position;
            if (at != anchor.GetPoint(at.Snapshot) || !View.Selection.IsEmpty) { Hide(); return false; }
            var breakText = at.GetContainingLine().GetLineBreakText();
            if (breakText.Length == 0) breakText = View.Options.GetNewLineCharacter();
            // Dopo Invio il rientro può esistere solo sullo schermo: diventa testo insieme alla proposta.
            var text = (caret.IsInVirtualSpace ? operations.GetWhitespaceForVirtualSpace(caret) : "") + proposal.Replace("\n", breakText);
            changing = true;
            try
            {
                Forget();
                using (var edit = View.TextBuffer.CreateEdit())
                {
                    if (!edit.Insert(at, text) || edit.Apply() == at.Snapshot) return false;
                }
                View.Caret.MoveTo(new SnapshotPoint(View.TextSnapshot, at.Position + text.Length));
                View.Caret.EnsureVisible();
            }
            finally { changing = false; }
            return true;
        }

        // --- Disegno -------------------------------------------------------------------------------------------------

        /// <summary>Lascia sotto la riga del cursore lo spazio per le altre righe della proposta.</summary>
        public LineTransform Transform(ITextViewLine line)
        {
            var normal = line.DefaultLineTransform;
            if (!IsVisible || !line.ContainsBufferPosition(anchor.GetPoint(line.Snapshot))) return normal;
            var more = proposal.Count(c => c == '\n');
            return more == 0 ? normal : new LineTransform(normal.TopSpace, normal.BottomSpace + more * View.LineHeight, normal.VerticalScale);
        }

        private void Arrange() => Arrange(anchor);

        /// <summary>Ricalcola la disposizione delle righe tenendo ferma quella del cursore; il disegno segue in LayoutChanged.</summary>
        private void Arrange(ITrackingPoint point)
        {
            if (View.InLayout || View.TextViewLines == null) return;
            var at = point.GetPoint(View.TextSnapshot);
            var line = View.TextViewLines.GetTextViewLineContainingBufferPosition(at);
            if (line != null && line.VisibilityState != VisibilityState.Unattached) View.DisplayTextLineContainingBufferPosition(line.Start, line.Top - View.ViewportTop, ViewRelativePosition.Top);
            Draw();
        }

        private void OnLayout(object sender, TextViewLayoutChangedEventArgs e) => Draw();

        private void Draw()
        {
            layer.RemoveAllAdornments();
            if (!IsVisible || View.IsClosed || View.TextViewLines == null) return;
            var at = anchor.GetPoint(View.TextSnapshot);
            var line = View.TextViewLines.GetTextViewLineContainingBufferPosition(at);
            if (line == null || line.VisibilityState < VisibilityState.PartiallyVisible) return;
            var caret = View.Caret.Position.VirtualBufferPosition;
            var left = line.GetExtendedCharacterBounds(caret.Position == at ? caret : new VirtualSnapshotPoint(at)).Leading;
            var tab = new string(' ', Math.Max(1, View.Options.GetTabSize()));
            var rows = proposal.Replace("\t", tab).Split('\n');
            var rest = RestOfLine(at).TrimEnd();
            for (var i = 0; i < rows.Length; ++i)
            {
                var block = Row(rows[i], i == 0 ? rest : "");
                Canvas.SetLeft(block, i == 0 ? left : line.TextLeft);
                Canvas.SetTop(block, line.TextTop + i * View.LineHeight);
                layer.AddAdornment(AdornmentPositioningBehavior.TextRelative, line.Extent, null, block, null);
            }
        }

        /// <summary>Una riga della proposta. Se dopo il cursore c'è già del testo, lo copre e lo ripete dopo la parte nuova.</summary>
        private TextBlock Row(string text, string rest)
        {
            var properties = View.FormattedLineSource.DefaultTextProperties;
            var faint = properties.ForegroundBrush.Clone();
            faint.Opacity = 0.45;
            faint.Freeze();
            var block = new TextBlock
            {
                FontFamily = properties.Typeface.FontFamily,
                FontSize = properties.FontRenderingEmSize,
                IsHitTestVisible = false,
            };
            TextOptions.SetTextFormattingMode(block, View.FormattedLineSource.UseDisplayMode ? TextFormattingMode.Display : TextFormattingMode.Ideal);
            block.Inlines.Add(new Run(text) { Foreground = faint });
            if (rest.Length > 0)
            {
                block.Background = View.Background;
                block.Inlines.Add(new Run(rest) { Foreground = properties.ForegroundBrush });
            }
            return block;
        }
    }
}
