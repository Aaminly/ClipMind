#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <llama.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
constexpr int MaxInput = 2 * 1024 * 1024;
constexpr int Context = 8192;
void require(bool valid, const char *message) { if (!valid) throw std::runtime_error(message); }
std::vector<llama_token> tokenize(const llama_vocab *vocab, const QByteArray &text, bool special) {
    int count = llama_tokenize(vocab, text.constData(), text.size(), nullptr, 0, true, special);
    require(count < 0, "Empty or invalid input text");
    std::vector<llama_token> result(-count);
    count = llama_tokenize(vocab, text.constData(), text.size(), result.data(), result.size(), true, special);
    require(count > 0, "Tokenization failed");
    result.resize(count);
    return result;
}
QJsonObject run(const QStringList &args, const QJsonObject &request) {
    require(args.size() == 3 && args[1] == "--model", "Usage: ClipMindLocalInference --model absolute.gguf");
    const QFileInfo file(args[2]);
    require(file.isAbsolute() && file.isFile() && file.suffix().toLower() == "gguf", "A local absolute GGUF model path is required");
    const QString operation = request.value("operation").toString();
    const bool embed = operation == "embed";
    require(embed || operation == "generate", "Unsupported operation");
    const QJsonArray texts = request.value("texts").toArray();
    const int maxTokens = request.value("maxTokens").toInt(768);
    if (embed) {
        require(request.value("texts").isArray() && !texts.isEmpty() && texts.size() <= 128, "Expected 1 to 128 texts");
        for (const auto &text : texts) require(text.isString() && !text.toString().trimmed().isEmpty(), "Every embedding text must be a nonempty string");
    } else {
        require(request.value("system").isString() && request.value("prompt").isString() && !request.value("prompt").toString().trimmed().isEmpty(), "Expected system and nonempty prompt strings");
        require(!request.contains("maxTokens") || (request.value("maxTokens").isDouble() && request.value("maxTokens").toDouble() == maxTokens), "maxTokens must be an integer");
        require(maxTokens >= 1 && maxTokens <= 2048, "maxTokens must be between 1 and 2048");
        // Content is passed through llama's C-string chat API, then special-token parsing.
        // Reject structural tokens and NUL rather than altering or silently cutting sources.
        for (const char *field : {"system", "prompt"}) {
            const QString content = request.value(field).toString();
            require(!content.contains(QChar(0)) && !content.contains("<|im_start|>") &&
                    !content.contains("<|im_end|>") && !content.contains("<|endoftext|>"),
                    "Message contains reserved control tokens or NUL; use plain text sources");
        }
    }
    auto modelParams = llama_model_default_params();
#ifdef __APPLE__
    modelParams.n_gpu_layers = -1;
#else
    modelParams.n_gpu_layers = 0;
#endif
    using Model = std::unique_ptr<llama_model, decltype(&llama_model_free)>;
    Model model(llama_model_load_from_file(QFile::encodeName(args[2]).constData(), modelParams), llama_model_free);
    require(bool(model), "Could not load local model");
    const auto *vocab = llama_model_get_vocab(model.get());
    auto params = llama_context_default_params();
    params.n_ctx = std::min(Context, llama_model_n_ctx_train(model.get()));
    params.n_batch = params.n_ctx;
    params.n_ubatch = embed ? params.n_ctx : 512;
    params.n_threads = params.n_threads_batch = std::max(1, std::min(8, QThread::idealThreadCount()));
    params.embeddings = embed;
    if (embed) params.pooling_type = LLAMA_POOLING_TYPE_LAST;
    using Ctx = std::unique_ptr<llama_context, decltype(&llama_free)>;
    Ctx ctx(llama_init_from_model(model.get(), params), llama_free);
    require(bool(ctx), "Could not allocate local inference context");
    if (embed) {
        QJsonArray embeddings;
        for (const auto &text : texts) {
            auto tokens = tokenize(vocab, text.toString().toUtf8(), false);
            require(tokens.size() <= params.n_ctx, "Embedding text exceeds context limit; split source first");
            llama_memory_clear(llama_get_memory(ctx.get()), true);
            auto batch = llama_batch_get_one(tokens.data(), tokens.size());
            require(llama_decode(ctx.get(), batch) == 0, "Embedding evaluation failed");
            const float *values = llama_get_embeddings_seq(ctx.get(), 0);
            require(values != nullptr, "Model did not return embeddings");
            const int dimension = llama_model_n_embd(model.get());
            double norm = 0;
            for (int i=0; i<dimension; ++i) norm += double(values[i]) * values[i];
            require(std::isfinite(norm) && norm > 0, "Model returned invalid embeddings");
            QJsonArray vector;
            for (int i=0; i<dimension; ++i) vector.append(values[i] / std::sqrt(norm));
            embeddings.append(vector);
        }
        return {{"embeddings", embeddings}};
    }
    // The bundled Qwen3 chat format uses an empty thinking prefill to disable reasoning.
    const QByteArray system = request.value("system").toString().toUtf8();
    const QByteArray prompt = request.value("prompt").toString().toUtf8();
    const llama_chat_message messages[] = {{"system", system.constData()}, {"user", prompt.constData()}};
    const char *chatTemplate = llama_model_chat_template(model.get(), nullptr);
    require(chatTemplate != nullptr, "Generation model has no chat template");
    int length = llama_chat_apply_template(chatTemplate, messages, 2, true, nullptr, 0);
    require(length > 0, "Unsupported generation chat template");
    QByteArray formatted(length, '\0');
    require(llama_chat_apply_template(chatTemplate, messages, 2, true, formatted.data(), formatted.size()) == length, "Could not format chat");
    formatted += "<think>\n\n</think>\n\n";
    auto tokens = tokenize(vocab, formatted, true);
    require(tokens.size() + maxTokens <= params.n_ctx, "Generation input and requested output exceed 8192-token context; shorten sources");
    auto batch = llama_batch_get_one(tokens.data(), tokens.size());
    require(llama_decode(ctx.get(), batch) == 0, "Prompt evaluation failed");
    using Sampler = std::unique_ptr<llama_sampler, decltype(&llama_sampler_free)>;
    Sampler sampler(llama_sampler_init_greedy(), llama_sampler_free);
    QByteArray output;
    for (int i=0; i<maxTokens; ++i) {
        auto token = llama_sampler_sample(sampler.get(), ctx.get(), -1);
        if (llama_vocab_is_eog(vocab, token)) return {{"text", QString::fromUtf8(output).trimmed()}};
        QByteArray piece(256, '\0');
        int size = llama_token_to_piece(vocab, token, piece.data(), piece.size(), 0, false);
        if (size < 0) {
            piece.resize(-size);
            size = llama_token_to_piece(vocab, token, piece.data(), piece.size(), 0, false);
        }
        require(size >= 0, "Could not decode generated token");
        output.append(piece.constData(), size);
        batch = llama_batch_get_one(&token, 1);
        require(llama_decode(ctx.get(), batch) == 0, "Generation evaluation failed");
    }
    throw std::runtime_error("Generation reached output token limit; no partial answer returned");
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Upstream diagnostics may include model paths; the protocol emits only bounded errors.
    llama_log_set([](ggml_log_level, const char *, void *) {}, nullptr);
    int status = 0;
    QJsonObject response;
    try {
        QFile input;
        require(input.open(stdin, QIODevice::ReadOnly), "Could not read request");
        QByteArray bytes;
        while (bytes.size() <= MaxInput) {
            const QByteArray chunk = input.read(std::min(65536, MaxInput + 1 - int(bytes.size())));
            if (chunk.isEmpty()) {
                require(input.error() == QFileDevice::NoError, "Could not read request");
                break;
            }
            bytes += chunk;
        }
        require(bytes.size() <= MaxInput, "Request exceeds 2 MiB");
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(bytes, &error);
        require(error.error == QJsonParseError::NoError && document.isObject(), "Expected a single JSON object");
        llama_backend_init();
        response = run(app.arguments(), document.object());
    } catch (const std::exception &error) {
        status = 1;
        response = {{"error", QString::fromUtf8(error.what())}};
    }
    llama_backend_free();
    const auto output = QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(output.constData(), 1, output.size(), stdout);
    return status;
}
