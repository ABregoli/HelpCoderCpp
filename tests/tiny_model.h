#pragma once
// Modello GGUF minuscolo con pesi casuali: percorre per intero caricamento, lettura e generazione di llama.cpp in pochi millisecondi.
#include <ggml.h>
#include <gguf.h>

#include <array>
#include <cstdio>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace hc::test {
/// Un token per byte, più inizio e fine. path è UTF-8. Con completes conosce i token per completare il codice.
inline void writeTinyModel(const std::string& path, int trainedContext = 4096, bool completes = true) {
    constexpr int kEmbedding = 32, kHidden = 64, kVocabulary = 259;
    const std::unique_ptr<ggml_context, decltype(&ggml_free)> memory(ggml_init({1 << 20, nullptr, false}), ggml_free);
    const std::unique_ptr<gguf_context, decltype(&gguf_free)> file(gguf_init_empty(), gguf_free);
    auto* g = file.get();
    gguf_set_val_str(g, "general.architecture", "llama");
    gguf_set_val_u32(g, "llama.context_length", static_cast<std::uint32_t>(trainedContext));
    gguf_set_val_u32(g, "llama.embedding_length", kEmbedding);
    gguf_set_val_u32(g, "llama.block_count", 1);
    gguf_set_val_u32(g, "llama.feed_forward_length", kHidden);
    gguf_set_val_u32(g, "llama.attention.head_count", 4);
    gguf_set_val_f32(g, "llama.attention.layer_norm_rms_epsilon", 1e-5f);

    std::vector<std::string> tokens{"<unk>", "<s>", "</s>"};
    std::vector<int> types{2, 3, 3};  // sconosciuto, di controllo
    for (int i = 0; i < 256; ++i) {
        std::array<char, 8> name{};
        std::snprintf(name.data(), name.size(), "<0x%02X>", static_cast<unsigned>(i));
        tokens.emplace_back(name.data());
        types.push_back(6);  // byte
    }
    std::vector<const char*> names;
    for (const auto& t : tokens) names.push_back(t.c_str());
    const std::vector<float> scores(tokens.size(), 0.0f);
    gguf_set_val_str(g, "tokenizer.ggml.model", "llama");
    gguf_set_arr_str(g, "tokenizer.ggml.tokens", names.data(), names.size());
    gguf_set_arr_data(g, "tokenizer.ggml.scores", GGUF_TYPE_FLOAT32, scores.data(), scores.size());
    gguf_set_arr_data(g, "tokenizer.ggml.token_type", GGUF_TYPE_INT32, types.data(), types.size());
    gguf_set_val_u32(g, "tokenizer.ggml.bos_token_id", 1);
    gguf_set_val_u32(g, "tokenizer.ggml.eos_token_id", 2);
    if (completes) {
        // Tre byte che nel codice non compaiono.
        gguf_set_val_u32(g, "tokenizer.ggml.fim_pre_token_id", 4);
        gguf_set_val_u32(g, "tokenizer.ggml.fim_suf_token_id", 5);
        gguf_set_val_u32(g, "tokenizer.ggml.fim_mid_token_id", 6);
    }

    std::mt19937 random(7);
    const auto tensor = [&](const char* name, int columns, int rows) {
        auto* t = rows ? ggml_new_tensor_2d(memory.get(), GGML_TYPE_F32, columns, rows) : ggml_new_tensor_1d(memory.get(), GGML_TYPE_F32, columns);
        ggml_set_name(t, name);
        auto* data = static_cast<float*>(t->data);
        for (std::int64_t i = 0; i < ggml_nelements(t); ++i) data[i] = rows ? static_cast<float>(random() % 2001) / 1000.0f - 1.0f : 1.0f;
        gguf_add_tensor(g, t);
    };
    tensor("token_embd.weight", kEmbedding, kVocabulary);
    tensor("output_norm.weight", kEmbedding, 0);
    tensor("output.weight", kEmbedding, kVocabulary);
    tensor("blk.0.attn_norm.weight", kEmbedding, 0);
    for (const char* n : {"blk.0.attn_q.weight", "blk.0.attn_k.weight", "blk.0.attn_v.weight", "blk.0.attn_output.weight"}) tensor(n, kEmbedding, kEmbedding);
    tensor("blk.0.ffn_norm.weight", kEmbedding, 0);
    tensor("blk.0.ffn_gate.weight", kEmbedding, kHidden);
    tensor("blk.0.ffn_up.weight", kEmbedding, kHidden);
    tensor("blk.0.ffn_down.weight", kHidden, kEmbedding);
    if (!gguf_write_to_file(g, path.c_str(), false)) throw std::runtime_error("modello di prova non scritto");
}
} // namespace hc::test
