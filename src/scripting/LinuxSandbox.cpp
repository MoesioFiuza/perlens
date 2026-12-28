#include "LinuxSandbox.hpp"

#include <cerrno>
#include <cstring>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

namespace perflens::scripting {
namespace {

bool set_limit(int resource, rlim_t value) {
    rlimit lim{};
    lim.rlim_cur = value;
    lim.rlim_max = value;
    return ::setrlimit(resource, &lim) == 0;
}

void allow_nr(std::vector<sock_filter>& f, int nr) {
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, static_cast<__u32>(nr), 0, 1));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
}

bool install_seccomp() {
    std::vector<sock_filter> f;
    f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)));
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));

    const int allowed[] = {
        __NR_read,       __NR_write,     __NR_close,          __NR_lseek,
        __NR_fstat,
#ifdef __NR_newfstatat
        __NR_newfstatat,
#endif
        __NR_brk,        __NR_mmap,      __NR_munmap,         __NR_mprotect,
        __NR_madvise,    __NR_exit,      __NR_exit_group,     __NR_rt_sigreturn,
        __NR_rt_sigprocmask, __NR_rt_sigaction, __NR_futex,   __NR_getpid,
        __NR_gettid,     __NR_clock_gettime,
#ifdef __NR_clock_nanosleep
        __NR_clock_nanosleep,
#endif
        __NR_nanosleep,  __NR_restart_syscall, __NR_set_tid_address, __NR_set_robust_list,
#ifdef __NR_rseq
        __NR_rseq,
#endif
        __NR_writev,     __NR_readv,
#ifdef __NR_getrandom
        __NR_getrandom,
#endif
#ifdef __NR_gettimeofday
        __NR_gettimeofday,
#endif
#ifdef __NR_poll
        __NR_poll,
#endif
#ifdef __NR_ppoll
        __NR_ppoll,
#endif
    };
    for (int nr : allowed) {
        allow_nr(f, nr);
    }
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));

    sock_fprog prog{};
    prog.len = static_cast<unsigned short>(f.size());
    prog.filter = f.data();
    if (::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0) {
        return true;
    }
    return syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == 0;
}

} // namespace

IsolationStatus apply_worker_isolation() {
    IsolationStatus st;
    (void)::prctl(PR_SET_DUMPABLE, 0);
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        st.detail = std::string("no_new_privs: ") + std::strerror(errno);
        return st;
    }
    st.no_new_privs = true;

    const bool limits = set_limit(RLIMIT_AS, 64ull * 1024ull * 1024ull) && set_limit(RLIMIT_CPU, 2)
        && set_limit(RLIMIT_NOFILE, 16) && set_limit(RLIMIT_CORE, 0) && set_limit(RLIMIT_FSIZE, 0);
    st.rlimits = limits;
    if (!limits) {
        st.detail = std::string("rlimit: ") + std::strerror(errno);
        return st;
    }
    if (!install_seccomp()) {
        st.detail = std::string("seccomp: ") + std::strerror(errno);
        return st;
    }
    st.seccomp = true;
    st.ok = true;
    st.detail = "no_new_privs+RLIMIT_AS/CPU/NOFILE/CORE/FSIZE+seccomp-bpf";
    return st;
}

} // namespace perflens::scripting
