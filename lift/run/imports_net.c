/* Networking is reported as unavailable. */
#include <errno.h>
#include <string.h>
#include "runtime.h"

#define FAIL(name) IMP(name) { set_guest_errno(100 /* ENETDOWN */); RET(-1); }
FAIL(socket) FAIL(connect) FAIL(bind) FAIL(listen) FAIL(accept) FAIL(send) FAIL(recv) FAIL(sendto)
FAIL(recvfrom) FAIL(select) FAIL(setsockopt) FAIL(getpeername) FAIL(getsockname) FAIL(ioctl)
IMP(gethostbyname) { RET(0); }
IMP(gethostname) { strncpy(S(0), "switch", A(1)); RET(0); }
IMP(inet_addr) { RET(~0u); }
IMP(inet_ntoa) { static u32 s; if (!s) { s = heap_alloc(16, 16); strcpy((char *)host_ptr(s), "0.0.0.0"); } RET(s); }
