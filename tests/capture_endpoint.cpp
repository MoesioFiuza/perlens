#include "frames/Endpoint.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails = 0;
static void expect(bool ok, const char* msg) {
    if (!ok) {
        std::cerr << "FAIL " << msg << "\n";
        ++fails;
    } else {
        std::cout << "  ok " << msg << "\n";
    }
}

int main() {
    auto tmpl = (std::filesystem::current_path() / "build" / "debug" / "perflens-ipc-XXXXXX").string();
    std::vector<char> dir(tmpl.begin(), tmpl.end());
    dir.push_back('\0');
    if (!::mkdtemp(dir.data())) {
        std::cerr << "mkdtemp falhou\n";
        return 2;
    }
    ::chmod(dir.data(), 0700);
    ::setenv("XDG_RUNTIME_DIR", dir.data(), 1);
    ::unsetenv("PERFLENS_FRAME_SOCKET");

    perflens::frames::EndpointPaths p;
    expect(perflens::frames::default_paths(p), "paths");
    expect(p.socket.find("perflens/capture.sock") != std::string::npos, "nome estável");

    std::string error;
    perflens::frames::CaptureBind a;
    const bool opened = a.open(error);
    if (!opened) {
        std::cerr << "open: [" << error << "]\n";
    }
    expect(opened, "bind");
    expect(a.path() == p.socket, "mesmo caminho");
    expect(::access(a.path().c_str(), F_OK) == 0, "socket existe");

    perflens::frames::CaptureBind b;
    expect(!b.open(error), "exclusivo");
    expect(error.find("activo") != std::string::npos || error.find("uso") != std::string::npos, "mensagem");

    const int fd = perflens::frames::connect_producer(a.path().c_str());
    expect(fd >= 0, "connect");
    if (fd >= 0) {
        ::close(fd);
    }

    a.close();
    perflens::frames::CaptureBind c;
    expect(c.open(error), "rebind após encerrar");
    expect(c.path() == p.socket, "identidade do directório");
    c.close();

    namespace fr = perflens::frames;
    const auto claims = p.dir + "/claims/";
    auto raw_claim = [&](const std::string& name, const std::string& body, mode_t mode = 0600) {
        const auto path = claims + name;
        const int out = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
        if (out >= 0) {
            (void)!::write(out, body.data(), body.size());
            ::fchmod(out, mode);
            ::close(out);
        }
        return path;
    };
    const auto self = ::getpid();
    const auto ns = fr::pid_namespace(self);
    const auto start = fr::process_start(self);
    expect(fr::nspid_relation(self, unsigned(self)) == fr::NspidView::Match, "NSpid do próprio processo");
    {
        const auto ids = fr::nspid_list(self);
        expect(ids.empty() || std::find(ids.begin(), ids.end(), self) != ids.end(),
               "NSpid inclui o PID visto pelo receptor");
    }
    expect(self == 1 || fr::nspid_relation(self, 1) == fr::NspidView::Mismatch
               || fr::nspid_relation(self, 1) == fr::NspidView::Unknown,
           "NSpid alheio não identifica");

    expect(fr::valid_app_id("steam:3669870") && fr::valid_app_id("native:2f1c-ab")
               && fr::valid_app_id("epic:dc9d2e595d0e4650b35d659f90d41059"),
           "identidades válidas");
    expect(!fr::valid_app_id("steam:") && !fr::valid_app_id("steam:12a") && !fr::valid_app_id("x:1")
               && !fr::valid_app_id("native:a b") && !fr::valid_app_id("steam:12345678901")
               && !fr::valid_app_id("epic:") && !fr::valid_app_id("epic:bad id")
               && !fr::valid_app_id("steam:2638890x"),
           "identidades recusadas");
    expect(!fr::write_app_claim(self, "steam:../x", error), "claim com identidade inválida recusado");
    expect(fr::resolve_app_claim(self).empty(), "sem claim, identidade desconhecida");
    expect(fr::write_app_claim(self, "steam:3669870", error), "claim");
    expect(fr::resolve_app_claim(self) == "steam:3669870", "claim do próprio processo");

    // Descendentes (filho e neto) herdam a identidade do ancestral que declarou.
    auto in_descendant = [&](int depth) {
        int pipefd[2];
        if (::pipe(pipefd) != 0) {
            return std::string("pipe");
        }
        const pid_t child = ::fork();
        if (child == 0) {
            ::close(pipefd[0]);
            for (int i = 1; i < depth; ++i) {
                const pid_t next = ::fork();
                if (next > 0) {
                    int st = 0;
                    ::waitpid(next, &st, 0);
                    ::_exit(0);
                }
            }
            const auto id = fr::resolve_app_claim(::getpid());
            (void)!::write(pipefd[1], id.data(), id.size());
            ::_exit(0);
        }
        ::close(pipefd[1]);
        char buf[128]{};
        const auto n = ::read(pipefd[0], buf, sizeof buf - 1);
        ::close(pipefd[0]);
        int st = 0;
        ::waitpid(child, &st, 0);
        return std::string(buf, n > 0 ? std::size_t(n) : 0);
    };
    expect(in_descendant(1) == "steam:3669870", "filho resolve pelo ancestral");
    expect(in_descendant(3) == "steam:3669870", "bisneto resolve pelo ancestral");

    // PID reutilizado: mesmo PID, outro início. Não identifica e é removido.
    raw_claim(std::to_string(self),
              "perflens-claim 1 " + std::to_string(start + 1) + ' ' + std::to_string(ns) + " steam:3669870\n");
    expect(fr::resolve_app_claim(self).empty(), "início divergente não identifica");
    expect(fr::sweep_claims() == 1, "claim de PID reutilizado removido");
    expect(::access((claims + std::to_string(self)).c_str(), F_OK) != 0, "ficheiro obsoleto apagado");

    // Outro namespace de PID: não identifica e não é removido pela ausência do PID.
    const auto foreign = raw_claim("4000000", "perflens-claim 1 77 " + std::to_string(ns + 1) + " steam:10\n");
    raw_claim(std::to_string(self),
              "perflens-claim 1 " + std::to_string(start) + ' ' + std::to_string(ns + 1) + " steam:10\n");
    expect(fr::resolve_app_claim(self).empty(), "claim de outro namespace não identifica");
    expect(fr::sweep_claims() == 0 && ::access(foreign.c_str(), F_OK) == 0, "claim de outro namespace preservado");
    ::unlink((claims + std::to_string(self)).c_str());

    // Processo morto no mesmo namespace: removido.
    const auto dead = raw_claim("4000001", "perflens-claim 1 77 " + std::to_string(ns) + " steam:10\n");
    expect(fr::sweep_claims() == 1 && ::access(dead.c_str(), F_OK) != 0, "claim de processo morto removido");

    // Formatos e permissões inesperados.
    fr::AppClaim parsed;
    const auto valid_body = "perflens-claim 1 " + std::to_string(start) + ' ' + std::to_string(ns) + " steam:10\n";
    expect(fr::read_claim_file(raw_claim("5000001", valid_body), parsed) && parsed.app_id == "steam:10",
           "claim bem formado");
    expect(!fr::read_claim_file(raw_claim("5000002", valid_body, 0644), parsed), "permissões abertas recusadas");
    expect(!fr::read_claim_file(raw_claim("5000003", "steam:10\n"), parsed), "formato antigo recusado");
    expect(!fr::read_claim_file(raw_claim("5000004", valid_body + std::string(400, 'x')), parsed),
           "tamanho excessivo recusado");
    expect(!fr::read_claim_file(raw_claim("5000005", "perflens-claim 1 1 1 steam:1;rm\n"), parsed),
           "identidade malformada recusada");
    const auto link = claims + "5000006";
    expect(::symlink((claims + "5000001").c_str(), link.c_str()) == 0 && !fr::read_claim_file(link, parsed),
           "symlink recusado");
    raw_claim(std::to_string(self), valid_body);
    expect(fr::resolve_app_claim(self) == "steam:10", "claim válido volta a identificar");

    std::error_code ec;
    std::filesystem::remove_all(dir.data(), ec);
    if (fails) {
        std::cerr << fails << " falhas\n";
        return 1;
    }
    std::cout << "capture-endpoint: ok\n";
    return 0;
}
