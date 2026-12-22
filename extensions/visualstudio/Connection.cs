using System;
using System.ComponentModel.Composition;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json.Linq;

namespace HelpCoder.VisualStudio
{
    /// <summary>Collegamento con HelpCoderCpp su 127.0.0.1, con riconnessione automatica. Vedi docs/PROTOCOLLO_EDITOR.md.</summary>
    [Export(typeof(Connection))]
    internal sealed class Connection
    {
        private const int Protocol = 1;
        private readonly SemaphoreSlim writing = new SemaphoreSlim(1, 1);
        private volatile Stream stream;

        /// <summary>Messaggio ricevuto; chiamato da un thread in background.</summary>
        public event Action<JObject> Received;
        /// <summary>true quando il programma ha riconosciuto l'estensione.</summary>
        public event Action<bool> StateChanged;

        public Connection() { _ = Task.Run(RunAsync); }

        public bool IsConnected => stream != null;

        private static string ConnectionFile()
        {
            var home = Environment.GetEnvironmentVariable("HELPCODER_HOME");
            if (string.IsNullOrEmpty(home)) home = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "HelpCoderCpp");
            return Path.Combine(home, "editor.json");
        }

        private async Task RunAsync()
        {
            var delay = 1000;
            while (true)
            {
                try
                {
                    if (File.Exists(ConnectionFile()))
                    {
                        var info = JObject.Parse(File.ReadAllText(ConnectionFile()));
                        using (var client = new TcpClient { NoDelay = true })
                        {
                            await client.ConnectAsync(IPAddress.Loopback, (int)info["port"]).ConfigureAwait(false);
                            await ServeAsync(client.GetStream(), (string)info["token"], () => delay = 1000).ConfigureAwait(false);
                        }
                    }
                }
                catch (Exception e) when (e is IOException || e is SocketException || e is Newtonsoft.Json.JsonException || e is UnauthorizedAccessException || e is ObjectDisposedException || e is ArgumentException)
                {
                    // Il programma non è in esecuzione: si riprova più tardi.
                }
                if (stream != null) { stream = null; StateChanged?.Invoke(false); }
                await Task.Delay(delay).ConfigureAwait(false);
                delay = Math.Min(delay * 2, 30000);
            }
        }

        private async Task ServeAsync(Stream s, string token, Action welcomed)
        {
            await WriteAsync(s, new JObject { ["type"] = "hello", ["protocol"] = Protocol, ["token"] = token, ["editor"] = "Visual Studio 2022" }).ConfigureAwait(false);
            using (var reader = new StreamReader(s, new UTF8Encoding(false)))
            {
                string line;
                while ((line = await reader.ReadLineAsync().ConfigureAwait(false)) != null)
                {
                    var message = JObject.Parse(line);
                    if ((string)message["type"] == "welcome") { stream = s; welcomed(); StateChanged?.Invoke(true); }
                    else if (stream != null) Received?.Invoke(message);
                }
            }
        }

        private async Task WriteAsync(Stream s, JObject message)
        {
            var bytes = Encoding.UTF8.GetBytes(message.ToString(Newtonsoft.Json.Formatting.None) + "\n");
            await writing.WaitAsync().ConfigureAwait(false);
            try { await s.WriteAsync(bytes, 0, bytes.Length).ConfigureAwait(false); }
            finally { writing.Release(); }
        }

        /// <summary>Invia un messaggio se il collegamento è attivo; gli errori chiudono il collegamento dal lato lettura.</summary>
        public async Task SendAsync(JObject message)
        {
            var s = stream;
            if (s == null) return;
            try { await WriteAsync(s, message).ConfigureAwait(false); }
            catch (Exception e) when (e is IOException || e is ObjectDisposedException) { }
        }
    }
}
