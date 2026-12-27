// Bounds usrsctp's memory on the DS without rebuilding the Wiistero pack (linked with --wrap, see the Makefile).
#include <sys/socket.h>
#include <cstdint>

struct socket;

namespace {

// libdatachannel raises both SCTP buffers to its 256 KB maximum message size, overriding the 32 KB the pack asks for. On a
// link the DS can't fill fast enough, that much queued data (and its packet buffers, 2-3 times the size) exhausts the heap.
constexpr int SEND_BUFFER = 32 * 1024;
constexpr int RECV_BUFFER = 64 * 1024;
// One data channel is all Wiistero opens; the default 1024 streams cost ~70 KB per connection
constexpr uint16_t STREAMS = 16;
// The DS links to at most three peers, so usrsctp's 64 KB connection hash table is almost all empty
constexpr int HASH_ELEMENTS = 31;

constexpr int PROTO_SCTP = 132;
constexpr int OPT_INITMSG = 3;
struct InitMsg {
    uint16_t outStreams, inStreams, maxAttempts, maxInitTimeout;
};

} // namespace

extern "C" {

int __real_usrsctp_setsockopt(struct socket*, int level, int name, const void* value, socklen_t len);
void* __real_sctp_hashinit_flags(int elements, void* type, unsigned long* mask, int flags);

int __wrap_usrsctp_setsockopt(struct socket* so, int level, int name, const void* value, socklen_t len) {
    if (level == SOL_SOCKET && (name == SO_SNDBUF || name == SO_RCVBUF) && len == sizeof(int)) {
        const int cap = name == SO_SNDBUF ? SEND_BUFFER : RECV_BUFFER;
        int size = *(const int*)value;
        if (size > cap) size = cap;
        return __real_usrsctp_setsockopt(so, level, name, &size, sizeof(size));
    }
    if (level == PROTO_SCTP && name == OPT_INITMSG && len >= sizeof(InitMsg)) {
        InitMsg init = *(const InitMsg*)value;
        init.outStreams = init.inStreams = STREAMS;
        return __real_usrsctp_setsockopt(so, level, name, &init, sizeof(init));
    }
    return __real_usrsctp_setsockopt(so, level, name, value, len);
}

void* __wrap_sctp_hashinit_flags(int elements, void* type, unsigned long* mask, int flags) {
    return __real_sctp_hashinit_flags(elements > HASH_ELEMENTS ? HASH_ELEMENTS : elements, type, mask, flags);
}

} // extern "C"
