#include "ai/schema_grammar.h"

#include <nlohmann/json.hpp>

#include "ai/backend.h"
#include "utils/string_util.h"

namespace hc::ai {
namespace {
using ordered = nlohmann::ordered_json;

/// Testo JSON esatto come stringa letterale GBNF.
std::string literal(const ordered& value) {
    auto s = util::replaceAll(value.dump(), "\\", "\\\\");
    return "\"" + util::replaceAll(std::move(s), "\"", "\\\"") + "\"";
}

class Writer {
public:
    /// Aggiunge le regole di un valore e restituisce il nome della principale.
    std::string value(const ordered& s, const std::string& name) {
        if (const auto e = s.find("enum"); e != s.end()) {
            std::vector<std::string> options;
            for (const auto& o : *e) options.push_back(literal(o));
            if (options.empty()) unsupported(s);
            return rule(name, "(" + util::join(options, " | ") + ") space");
        }
        const auto type = s.value("type", "");
        if (type == "object") return object(s, name);
        if (type == "array") return array(s, name);
        if (type == "string") {
            const auto max = s.value("maxLength", 0);
            return rule(name, "\"\\\"\" char{0," + (max > 0 ? std::to_string(max) : "") + "} \"\\\"\" space");
        }
        if (type == "integer") return rule(name, "integer space");
        if (type == "number") return rule(name, "integer (\".\" [0-9]{1,16})? space");
        if (type == "boolean") return rule(name, "(\"true\" | \"false\") space");
        unsupported(s);
    }
    [[nodiscard]] std::string text() const {
        return rules_ + "integer ::= \"-\"? (\"0\" | [1-9] [0-9]{0,15})\n"
                        "char ::= [^\"\\\\\\x7F\\x00-\\x1F] | \"\\\\\" ([\"\\\\/bfnrt] | \"u\" [0-9a-fA-F]{4})\n"
                        "space ::= | \" \" | \"\\n\"{1,2} [ \\t]{0,20}\n";
    }
private:
    [[noreturn]] static void unsupported(const ordered& s) { throw AiError(AiError::Kind::BadResponse, "Schema della risposta non supportato: " + s.dump()); }
    std::string rule(const std::string& name, const std::string& body) { rules_ += name + " ::= " + body + "\n"; return name; }
    std::string object(const ordered& s, const std::string& name) {
        std::string body = "\"{\" space";
        int i = 0;
        for (const auto& [key, v] : s.at("properties").items()) {
            // Il nome della regola non dipende dalla chiave, che può contenere caratteri non ammessi.
            const auto child = value(v, name + "-" + std::to_string(i));
            body += (i++ ? " \",\" space " : " ") + literal(key) + " space \":\" space " + child;
        }
        return rule(name, body + " \"}\" space");
    }
    std::string array(const ordered& s, const std::string& name) {
        const auto item = value(s.at("items"), name + "-item");
        const int min = s.value("minItems", 0), max = s.value("maxItems", 0);
        if (max != 0 && max < std::max(min, 1)) unsupported(s);
        const auto more = "(\",\" space " + item + "){" + std::to_string(std::max(min - 1, 0)) + "," + (max ? std::to_string(max - 1) : "") + "}";
        const auto items = item + " " + more;
        return rule(name, "\"[\" space " + (min == 0 ? "(" + items + ")?" : items) + " \"]\" space");
    }
    std::string rules_;
};
} // namespace

std::string grammarFromSchema(const std::string& schema) {
    const auto s = ordered::parse(schema, nullptr, false);
    if (!s.is_object()) throw AiError(AiError::Kind::BadResponse, "Schema della risposta non valido");
    Writer w;
    try { w.value(s, "root"); }
    catch (const nlohmann::json::exception& e) { throw AiError(AiError::Kind::BadResponse, std::string("Schema della risposta non valido: ") + e.what()); }
    return w.text();
}
} // namespace hc::ai
