#pragma once
/// @file gpu.h
/// Schede grafiche utilizzabili dal modello caricato nel programma, e scelta di quanta parte affidare loro.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/settings.h"

struct ggml_backend_device;

namespace hc::ai {
struct Gpu {
    std::string name;
    std::uint64_t free = 0, total = 0;       ///< memoria in byte
    bool integrated = false;                 ///< usa la RAM del computer
    ggml_backend_device* device = nullptr;
};

/// Prova in corso sulla scheda grafica. Un difetto del driver può chiudere il programma senza preavviso: finché
/// l'oggetto esiste c'è un file sul disco, e trovarlo all'avvio successivo significa che la prova non è finita.
class GpuTrial {
public:
    explicit GpuTrial(std::filesystem::path marker);
    ~GpuTrial();
    GpuTrial(const GpuTrial&) = delete;
    GpuTrial& operator=(const GpuTrial&) = delete;
    /// true se una prova precedente ha chiuso il programma. Con marker vuoto è sempre false.
    [[nodiscard]] static bool failedBefore(const std::filesystem::path& marker);
    /// Dimentica una prova fallita, così la scheda viene usata di nuovo. Non tocca una prova in corso.
    static void forget(const std::filesystem::path& marker);
private:
    std::filesystem::path marker_;
};

/// true se il programma è compilato con il supporto alle schede grafiche.
bool gpuSupported() noexcept;
/// Schede trovate. La prima chiamata avvia il driver: va protetta con GpuTrial.
std::vector<Gpu> findGpus();

/// Ripartizione del modello.
struct GpuPlan {
    struct Share { std::size_t gpu = 0; int layers = 0; };  ///< indice nell'elenco delle schede
    std::vector<Share> shares;               ///< vuoto: tutto sul processore
    std::string note;                        ///< perché la scheda non viene usata, per l'utente
    bool failed = false;                     ///< la scheda è stata provata e non ha funzionato
    [[nodiscard]] int layers() const;
};
/// Quanto spazio serve al modello.
struct ModelSize { std::uint64_t bytes = 0, cachePerLayer = 0; int layers = 0; };
/// @param choice kGpuAuto, kGpuNone oppure il nome di una scheda.
/// In automatico basta la scheda con più memoria libera se contiene tutto il modello: dividerlo con una più lenta rallenta.
/// Quella integrata si usa solo se non ce ne sono altre.
GpuPlan planGpu(const std::vector<Gpu>& gpus, const std::string& choice, const ModelSize& model);
/// Livelli da tenere su una scheda, da 0 a layers + 1 (l'ultimo è l'uscita), lasciando spazio per i calcoli.
int gpuLayers(std::uint64_t free, const ModelSize& model) noexcept;
} // namespace hc::ai
