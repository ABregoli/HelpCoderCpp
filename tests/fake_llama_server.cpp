// Sostituto di llama-server per i test. Dopo "GGUF" il file del modello indica come comportarsi:
// "lento" risponde 503 per un po', "guasto" termina con un errore, "crolla" termina alla prima richiesta.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include <httplib.h>

int main(int argc, char** argv) {
    std::string model, host, context;
    int port = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i];
        if (k == "-m") model = argv[i + 1];
        else if (k == "--host") host = argv[i + 1];
        else if (k == "--port") port = std::atoi(argv[i + 1]);
        else if (k == "-c") context = argv[i + 1];
    }
    std::ifstream in(model, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    std::printf("contesto %s\n", context.c_str());
    std::fflush(stdout);
    if (text.find("guasto") != std::string::npos) { std::printf("I avvio\nE error: memoria insufficiente\nE failed to load\n"); return 1; }
    const auto start = std::chrono::steady_clock::now();
    const auto wait = std::chrono::milliseconds(text.find("lento") != std::string::npos ? 700 : 0);
    httplib::Server s;
    s.Get("/health", [&](const httplib::Request&, httplib::Response& r) { if (std::chrono::steady_clock::now() - start < wait) r.status = 503; r.set_content("{}", "application/json"); });
    s.Post("/v1/chat/completions", [&](const httplib::Request&, httplib::Response& r) {
        if (text.find("crolla") != std::string::npos) std::_Exit(3);
        r.set_content("data: {\"choices\":[{\"delta\":{\"content\":\"{\\\"suggestions\\\":[]}\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n", "text/event-stream");
    });
    return s.listen(host, port) ? 0 : 2;
}
