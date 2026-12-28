#include "scripting/LinuxSandbox.hpp"
#include "scripting/Protocol.hpp"
#include "scripting/WorkerEval.hpp"

#include <iostream>
#include <unistd.h>

int main() {
    if (geteuid() == 0) {
        return 2;
    }
    const auto iso = perflens::scripting::apply_worker_isolation();
    perflens::scripting::IpcResponse hello;
    hello.id = "handshake";
    hello.ok = iso.ok;
    hello.isolated = iso.ok;
    hello.error = iso.detail;
    if (!perflens::scripting::write_frame(STDOUT_FILENO, perflens::scripting::encode_response(hello))) {
        return 3;
    }
    if (!iso.ok) {
        return 4;
    }
    while (true) {
        bool timed = false;
        const auto frame = perflens::scripting::read_frame(STDIN_FILENO, -1, &timed);
        if (!frame) {
            break;
        }
        const auto req = perflens::scripting::decode_request(*frame);
        perflens::scripting::IpcResponse res;
        if (!req) {
            res.error = "pedido IPC inválido";
        } else {
            res = perflens::scripting::evaluate_isolated(*req);
            res.isolated = true;
        }
        if (!perflens::scripting::write_frame(STDOUT_FILENO, perflens::scripting::encode_response(res))) {
            break;
        }
    }
    return 0;
}
