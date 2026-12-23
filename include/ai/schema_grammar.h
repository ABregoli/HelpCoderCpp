#pragma once
/// @file schema_grammar.h
/// Grammatica GBNF di llama.cpp ricavata da uno schema JSON.
#include <string>

namespace hc::ai {
/// Il modello può generare solo testo che rispetta lo schema, con i campi nell'ordine in cui sono elencati.
/// Sono ammessi oggetti (tutti i campi sono obbligatori), array, stringhe, enumerazioni, numeri, interi e booleani,
/// con maxLength, minItems e maxItems. Lancia AiError per ciò che non sa tradurre.
std::string grammarFromSchema(const std::string& schema);
} // namespace hc::ai
