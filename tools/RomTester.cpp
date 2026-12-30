#include "Core/NES.h"
#include "System/RomReader.h"
#include "MapperNames.h"
#include <chrono>
#include <array>
#include <stdexcept>
#include "RomReport.h"
#include <zlib.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace R2NES::Core;

namespace
{
    struct Options
    {
        fs::path directory = R"(E:\Entretenimento\Emuladores\Roms\NES)";
        fs::path output;
        std::string filter, strategy = "auto";
        unsigned seconds = 90, limit = 0, jobs = 3;
    };

    std::string lower(std::string s)
    {
        for (char &c : s)
            if (c >= 'A' && c <= 'Z')
                c += 'a' - 'A';
        return s;
    }

    Options parse(int argc, char **argv)
    {
        Options opt;
        for (int i = 1; i < argc; ++i)
        {
            const std::string key = argv[i];
            if (key == "--help")
            {
                std::cout << "R2NESV2-Tester [--rom-dir pasta] [--output pasta] [--filter texto] [--limit N]\n"
                             "  [--seconds 1..600] [--jobs 1..16] [--strategy auto|start|a|b|observe]\n";
                std::exit(0);
            }
            if (++i == argc)
                throw std::invalid_argument("Falta valor para " + key);
            const std::string value = argv[i];
            auto number = [&](unsigned maximum)
            {
                if (value.empty() || value.size() > 7 || value.find_first_not_of("0123456789") != std::string::npos)
                    throw std::invalid_argument("Valor invalido para " + key);
                const auto n = std::stoul(value);
                if (!n || n > maximum)
                    throw std::invalid_argument("Valor invalido para " + key);
                return unsigned(n);
            };
            if (key == "--rom-dir")
                opt.directory = fs::path(value);
            else if (key == "--output")
                opt.output = fs::path(value);
            else if (key == "--filter")
                opt.filter = lower(value);
            else if (key == "--seconds")
                opt.seconds = number(600);
            else if (key == "--limit")
                opt.limit = number(9999999);
            else if (key == "--jobs")
                opt.jobs = number(16);
            else if (key == "--strategy")
                opt.strategy = lower(value);
            else
                throw std::invalid_argument("Opcao desconhecida: " + key);
        }
        const auto &s = opt.strategy;
        if (s != "auto" && s != "start" && s != "a" && s != "b" && s != "observe")
            throw std::invalid_argument("Estrategia invalida");
        if (opt.output.empty())
            opt.output = opt.directory / "output";
        return opt;
    }

    std::vector<fs::path> scan(const Options &opt)
    {
        std::vector<fs::path> files;
        for (auto &item : fs::directory_iterator(opt.directory))
        {
            const auto &p = item.path();
            const auto ext = lower(p.extension().u8string());
            if ((ext == ".zip" || ext == ".nes" || ext == ".unf" || ext == ".unif") &&
                item.is_regular_file() && lower(p.filename().u8string()).find(opt.filter) != std::string::npos)
                files.push_back(p);
        }
        std::sort(files.begin(), files.end());
        if (opt.limit && files.size() > opt.limit)
            files.resize(opt.limit);
        if (files.empty())
            throw std::runtime_error("Nenhuma ROM encontrada.");
        return files;
    }

    // PNG RGB sem filtros, com uma linha por vez na ordem do framebuffer da PPU.
    using Bytes = std::vector<std::uint8_t>;
    void append32(Bytes &dest, std::uint32_t value)
    {
        for (int shift = 24; shift >= 0; shift -= 8)
            dest.push_back(std::uint8_t(value >> shift));
    }

    void chunk(Bytes &png, const char *type, const Bytes &data)
    {
        append32(png, std::uint32_t(data.size()));
        const auto offset = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), data.begin(), data.end());
        append32(png, crc32(0, png.data() + offset, uInt(data.size() + 4)));
    }

    Bytes sample(const uint32_t *pixels)
    {
        Bytes raw;
        raw.reserve((256 * 3 + 1) * 240);
        for (int y = 0; y < 240; ++y)
        {
            raw.push_back(0);
            for (int x = 0; x < 256; ++x)
            {
                const uint32_t argb = *pixels++;
                raw.push_back(uint8_t(argb >> 16));
                raw.push_back(uint8_t(argb >> 8));
                raw.push_back(uint8_t(argb));
            }
        }
        return raw;
    }

    void writePng(const fs::path &path, const Bytes &raw)
    {
        Bytes header, png{137, 80, 78, 71, 13, 10, 26, 10};
        append32(header, 256);
        append32(header, 240);
        header.insert(header.end(), {8, 2, 0, 0, 0});
        chunk(png, "IHDR", header);
        uLongf size = compressBound(uLong(raw.size()));
        Bytes compressed(size);
        if (compress2(compressed.data(), &size, raw.data(), uLong(raw.size()), 3) != Z_OK)
            throw std::runtime_error("Erro ao compactar PNG");
        compressed.resize(size);
        chunk(png, "IDAT", compressed);
        chunk(png, "IEND", {});
        std::ofstream file;
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(png.data()), png.size());
        file.close();
    }

    struct Result
    {
        std::string name, info, error;
        std::vector<std::string> warnings;
        std::vector<std::pair<unsigned, std::string>> images;
        int mapper = -1;
        bool missing = false, board = false;
        unsigned pc = 0, seconds = 0, probes = 0, changes = 0, frames = 0;
        double elapsed = 0;
        bool audio = false, response = false;
        int status() const { return !error.empty() ? 2 : !warnings.empty() ? 1
                                                                           : 0; }
    };

    std::string mapperLabel(int id)
    {
        if (id < 0)
            return "Mapper não identificado";
        std::ostringstream s;
        s << "Mapper " << std::setfill('0') << std::setw(3) << id << " · " << mapperName(id);
        return s.str();
    }

    unsigned buttons(const std::string &strategy, unsigned t, unsigned f)
    {
        using namespace IO;
        if (strategy == "observe" || t < 3)
            return 0;
        if (strategy == "auto" && t >= 30 && t % 10 < 3)
            return BUTTON_RIGHT | (t % 10 == 1 ? BUTTON_A : t % 10 == 2 ? BUTTON_B
                                                                        : 0);
        if (f >= 8 || t % 2)
            return 0;
        if (strategy == "start" || (strategy == "auto" && (t == 4 || t == 8 || t % 12 == 0)))
            return BUTTON_START;
        if (strategy == "b" || (strategy == "auto" && t % 6 == 0))
            return BUTTON_B;
        return BUTTON_A;
    }

    bool runFrame(NES &nes, unsigned input)
    {
        using namespace IO;
        auto &pad = nes.getJoysticks().controller1;
        for (auto key : {BUTTON_A, BUTTON_B, BUTTON_START, BUTTON_RIGHT})
            pad.setButton(key, (input & key) != 0);

        if (nes.isPAL())
            while (!nes.isFrameComplete())
                nes.stepPAL();
        else
            while (!nes.isFrameComplete())
                nes.stepNTSC();
        nes.clearFrameComplete();
        bool sound = false;
        auto &apu = nes.getApu();
        while (apu.hasSamples())
            sound |= std::abs(apu.getOutputSample()) > 0.001f;
        return sound;
    }

    std::string hexPc(unsigned pc)
    {
        std::ostringstream s;
        s << '$' << std::hex << std::uppercase << std::setw(4) << std::setfill('0') << pc;
        return s.str();
    }

    std::vector<unsigned> captureTimes(unsigned seconds)
    {
        std::vector<unsigned> times;
        for (unsigned s : {3u, 10u, 20u, 30u, 45u, 60u, 90u})
            if (s < seconds)
                times.push_back(s);
        times.push_back(seconds);

        // Em lotes curtos, divida o maior intervalo sem perder os marcos originais.
        while (times.size() < std::min(7u, seconds))
        {
            unsigned previous = 0, gap = 0;
            auto next = times.begin();
            for (auto it = times.begin(); it != times.end(); ++it)
            {
                if (*it - previous >= gap)
                {
                    gap = *it - previous;
                    next = it;
                }
                previous = *it;
            }
            times.insert(next, *next - gap / 2);
        }
        return times;
    }

    void testRom(const Options &opt, const fs::path &path, const std::string &prefix, Result &r)
    {
        std::string entry;
        Bytes bytes;
        if (!R2NES::System::readRomImage(path, bytes, &entry))
            throw std::runtime_error("Falha na leitura da ROM ou ZIP sem imagem válida");
        if (!entry.empty())
            r.info = entry + " · ";

        Cartridge::LoadInfo info;
        auto cart = std::make_shared<Cartridge>(bytes, &info);
        r.missing = info.missingMapper;
        r.board = info.unif.unsupported;
        r.mapper = info.mapper >= 0 ? info.mapper : unifMapper(info.unif.name);
        if (!info.unif.name.empty())
            r.info += "UNIF " + info.unif.name + " · ";
        r.info += mapperLabel(r.mapper);
        if (info.submapper >= 0)
            r.info += " · Submapper " + std::to_string(info.submapper);
        if (r.missing)
            throw std::runtime_error("Mapper ausente no R2NES · " + mapperLabel(r.mapper));
        if (r.board)
            throw std::runtime_error("Placa UNIF sem suporte · " + info.unif.name);
        if (!info.unifError.empty())
            throw std::runtime_error(info.unifError);
        if (!cart->isValid())
            throw std::runtime_error("Imagem inválida ou configuração de memória/submapper não suportada");

        // iNES usa o bit 0 do byte 9. NES 2.0 especifica o sistema no byte 12.
        const bool pal = bytes[0] == 'N' && ((bytes[7] & 12) == 8 ? (bytes[12] & 3) == 1 : bytes[9] == 1);
        r.info += pal ? " · PAL" : " · NTSC";
        const auto makeConsole = [&](std::shared_ptr<Cartridge> cartridge)
        {
            auto machine = std::make_unique<NES>();
            if (!machine->insertCartridge(std::move(cartridge)))
                throw std::runtime_error("Falha ao inserir o cartucho");
            if (pal)
                machine->setPAL(true); // A mudança de região já reinicia o console.
            else
                machine->reset();
            return machine;
        };
        auto nes = makeConsole(std::move(cart));
        std::unique_ptr<NES> neutral;
        const auto framesUntil = [pal](unsigned s)
        { return unsigned(std::lround(s * (pal ? 50.00698 : 60.09881))); };
        unsigned black = 0, still = 0, loop = 0;
        const auto shots = captureTimes(opt.seconds);
        Bytes previous;
        for (unsigned t = 0; t < opt.seconds; ++t)
        {
            const unsigned frames = framesUntil(t + 1) - framesUntil(t);
            const bool probe = !r.response && (t == 4 || t == 8 || t == 12 || t == 18 || t == 24 || t == 30 || t == 60) &&
                               buttons(opt.strategy, t, 0);
            // Cartucho independente. A sondagem nunca altera a execução principal.
            if (probe)
            {
                if (!neutral)
                    neutral = makeConsole(std::make_shared<Cartridge>(bytes));
                std::stringstream state;
                if (!nes->saveState(state) || !neutral->loadState(state))
                    throw std::runtime_error("Falha ao restaurar o estado de teste do controle");
                for (unsigned f = 0; f < frames; ++f)
                    runFrame(*neutral, 0);
                ++r.probes;
            }
            unsigned minPc = 0xffff, maxPc = 0;
            const auto start = std::chrono::steady_clock::now();
            for (unsigned f = 0; f < frames; ++f)
            {
                r.audio |= runFrame(*nes, buttons(opt.strategy, t, f));
                r.pc = nes->getCpu().pc;
                minPc = std::min(minPc, r.pc);
                maxPc = std::max(maxPc, r.pc);
            }
            r.elapsed += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            r.frames += frames;
            auto pixels = sample(nes->getPpu().getFrameBuffer());
            if (probe && pixels != sample(neutral->getPpu().getFrameBuffer()))
                r.response = true;
            const bool dark = std::all_of(pixels.begin(), pixels.end(), [](auto v)
                                          { return v == 0; });
            const bool same = pixels == previous;
            if (t && !same)
                ++r.changes;
            still = same ? still + 1 : 0;
            black = dark ? black + 1 : 0;
            loop = maxPc - minPc <= 16 ? loop + 1 : 0;
            const unsigned s = r.seconds = t + 1;
            if (std::binary_search(shots.begin(), shots.end(), s))
            {
                auto image = "images/" + prefix + "-" + std::to_string(s) + ".png";
                writePng(opt.output / image, pixels);
                r.images.emplace_back(s, image);
            }
            previous = std::move(pixels);
        }
        if (black >= 5)
            r.warnings.push_back("Tela preta por " + std::to_string(black) + " s");
        else if (still >= 12)
            r.warnings.push_back("Imagem estática por " + std::to_string(still) + " s");
        if (loop >= 5 && still >= 5)
            r.warnings.push_back("Possível loop do 6502");
        if (!r.audio && r.seconds >= 10)
            r.warnings.push_back("Sem áudio detectado");
        if (r.probes >= 2 && !r.response)
            r.warnings.push_back("Sem resposta visual nas sondagens");
    }

    std::string escape(const std::string &text)
    {
        std::string out;
        for (char c : text)
        {
            if (c == '&')
                out += "&amp;";
            else if (c == '<')
                out += "&lt;";
            else if (c == '>')
                out += "&gt;";
            else
                out += c;
        }
        return out;
    }

    const char *labels[] = {"Sem alertas", "Revisar", "Falhas"};

    void report(const fs::path &path, const Options &opt, const std::vector<Result> &results, size_t done)
    {
        unsigned counts[3]{}, missing = 0, boards = 0;
        std::map<int, std::array<unsigned, 3>> groups;
        for (const auto &r : results)
        {
            if (r.name.empty())
                continue;
            ++counts[r.status()];
            ++groups[r.mapper][r.status()];
            missing += r.missing;
            boards += r.board;
        }
        auto tmp = path;
        tmp += ".tmp";
        std::ofstream out;
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.open(tmp, std::ios::binary);
        out << reportStart << "<b>NES</b><small>"
            << done << " / " << results.size() << (results.size() == 1 ? " arquivo · " : " arquivos · ")
            << opt.seconds << " s · Controle " << opt.strategy << "</small></header>"
                                                                  "<details><summary>Como interpretar os resultados</summary>"
                                                                  "<p>As capturas usam tempo emulado. Cada sondagem compara um segundo com e sem comandos "
                                                                  "a partir do mesmo estado. Menus e cenas silenciosas podem gerar alertas. "
                                                                  "Os FPS medem a emulação principal com áudio e variam com a carga da máquina. "
                                                                  "As falhas incluem mappers ausentes e placas UNIF sem suporte. Para UNIF, o número indica "
                                                                  "a equivalência conhecida. Clique em uma captura e use as setas para navegar.</p></details>"
                                                                  "<details><summary>Resultados por mapper</summary><table><thead><tr>"
                                                                  "<th>Mapper</th><th>Total</th><th>Sem alertas</th><th>Revisar</th><th>Falhas</th></tr></thead><tbody>";
        for (const auto &[id, n] : groups)
            out << "<tr><td><button data-m='" << id << "'>" << escape(mapperLabel(id)) << "</button></td><td>"
                << n[0] + n[1] + n[2] << "</td><td>" << n[0] << "</td><td>" << n[1] << "</td><td>" << n[2] << "</td></tr>";
        out << "</tbody></table></details><nav><input type=search placeholder='Jogo ou mapper…' aria-label='Jogo ou mapper'>"
               "<select aria-label='Mapper'><option value=''>Todos os mappers</option>";
        for (const auto &group : groups)
            out << "<option value='" << group.first << "'>" << escape(mapperLabel(group.first)) << "</option>";
        out << "</select><button>Todos " << done << "</button>";
        for (int i = 0; i < 3; ++i)
            out << "<button>" << labels[i] << " " << counts[i] << "</button>";
        out << "<button>Mapper ausente " << missing << "</button><button>Placa UNIF sem suporte " << boards
            << "</button><output></output></nav><main>\n";
        for (auto &r : results)
        {
            if (r.name.empty())
                continue;
            out << "<article data-m='" << r.mapper << "' data-kind='" << (r.missing ? 3 : r.board ? 4
                                                                                                  : -1)
                << "' data-s=\"" << r.status() << "\"><h2><strong>" << escape(r.name)
                << "</strong><small>" << escape(r.info) << "</small><span>" << labels[r.status()] << "</span></h2>";
            if (!r.error.empty() || !r.warnings.empty())
            {
                out << "<ul>";
                if (!r.error.empty())
                    out << "<li>" << escape(r.error) << "</li>";
                for (auto &w : r.warnings)
                    out << "<li>" << escape(w) << "</li>";
                out << "</ul>";
            }
            if (r.seconds)
            {
                out << "<div class=shots>";
                for (auto &[s, image] : r.images)
                    out << "<a href=\"" << image << "\"><img loading=lazy alt='Captura' src=\"" << image << "\">"
                        << s << " s</a>";
                out << "</div><footer>PC " << hexPc(r.pc) << " · Áudio " << (r.audio ? "detectado" : "não detectado")
                    << " · Mudanças entre amostras: " << r.changes << " · Controle: "
                    << (!r.probes ? "não avaliado" : r.response ? "efeito visual detectado"
                                                                : "sem efeito visual observado")
                    << " · " << std::fixed << std::setprecision(1) << (r.elapsed > 0 ? r.frames / r.elapsed : 0)
                    << " FPS</footer>";
            }
            out << "</article>\n";
        }
        out << reportEnd;
        out.close();
        fs::rename(tmp, path);
    }
}

int main(int argc, char **argv)
try
{
    const auto opt = parse(argc, argv);
    const auto files = scan(opt);
    fs::create_directories(opt.output / "images");
    const auto now = std::time(nullptr);
    std::ostringstream stamp;
    stamp << "R2NESV2-" << std::put_time(std::localtime(&now), "%Y%m%d-%H%M%S");
    auto id = stamp.str();
    for (unsigned n = 1; fs::exists(opt.output / (id + ".html")); ++n)
        id = stamp.str() + "-" + std::to_string(n);
    const auto path = opt.output / (id + ".html");
    std::vector<Result> results(files.size());
    report(path, opt, results, 0);
    std::cout << "NES" << " | " << files.size()
              << (files.size() == 1 ? " arquivo | HTML: " : " arquivos | HTML: ") << path.u8string() << std::endl;
    std::atomic<size_t> next{0};
    std::mutex lock;
    size_t done = 0;
    auto lastReport = std::chrono::steady_clock::now();
    std::exception_ptr failure;
    auto work = [&]
    {
        try
        {
            for (;;)
            {
                const auto i = next.fetch_add(1);
                if (i >= files.size())
                    break;
                Result r;
                r.name = files[i].filename().u8string();
                try
                {
                    testRom(opt, files[i], id + "-" + std::to_string(i + 1), r);
                }
                catch (const std::exception &e)
                {
                    r.error = e.what();
                }
                std::lock_guard<std::mutex> guard(lock);
                results[i] = std::move(r);
                std::cout << "[" << ++done << "/" << files.size() << "] " << labels[results[i].status()]
                          << " - " << results[i].name << std::endl;
                // Limita a reescrita do HTML quando muitas ROMs falham logo na abertura.
                const auto now = std::chrono::steady_clock::now();
                if (done == files.size() || now - lastReport >= std::chrono::seconds(1))
                {
                    report(path, opt, results, done);
                    lastReport = now;
                }
            }
        }
        catch (...)
        {
            std::lock_guard<std::mutex> guard(lock);
            failure = std::current_exception();
            next = files.size();
        }
    };
    std::vector<std::thread> pool;
    pool.reserve(opt.jobs);
    try
    {
        for (unsigned i = 1; i < std::min<size_t>(opt.jobs, files.size()); ++i)
            pool.emplace_back(work);
    }
    catch (const std::system_error &)
    {
        std::cerr << "Usando menos tarefas simultâneas.\n";
    }
    work();
    for (auto &thread : pool)
        thread.join();
    if (failure)
        std::rethrow_exception(failure);
    std::cout << "Relatorio concluido em " << path.u8string() << std::endl;
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << "R2NESV2-Tester: " << e.what() << '\n';
    return 1;
}