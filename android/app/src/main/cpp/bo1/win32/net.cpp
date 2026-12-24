#include <windows.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int WSAStartup(unsigned short version, LPWSADATA data) {
    memset(data, 0, sizeof(*data));
    data->wVersion = data->wHighVersion = version;
    snprintf(data->szDescription, sizeof(data->szDescription), "BSD sockets");
    return 0;
}

int WSAGetLastError() {
    const int e = errno;
    if (e == EAGAIN || e == EWOULDBLOCK)
        return WSAEWOULDBLOCK;
    switch (e) {
        case 0: return 0;
        case EINTR: return WSAEINTR;
        case EBADF: return WSAEBADF;
        case EACCES: case EPERM: return WSAEACCES;
        case EFAULT: return WSAEFAULT;
        case EMFILE: return WSAEMFILE;
        case EINPROGRESS: return WSAEINPROGRESS;
        case EALREADY: return WSAEALREADY;
        case ENOTSOCK: return WSAENOTSOCK;
        case EDESTADDRREQ: return WSAEDESTADDRREQ;
        case EMSGSIZE: return WSAEMSGSIZE;
        case EPROTOTYPE: return WSAEPROTOTYPE;
        case ENOPROTOOPT: return WSAENOPROTOOPT;
        case EPROTONOSUPPORT: return WSAEPROTONOSUPPORT;
        case ESOCKTNOSUPPORT: return WSAESOCKTNOSUPPORT;
        case EOPNOTSUPP: return WSAEOPNOTSUPP;
        case EPFNOSUPPORT: return WSAEPFNOSUPPORT;
        case EAFNOSUPPORT: return WSAEAFNOSUPPORT;
        case EADDRINUSE: return WSAEADDRINUSE;
        case EADDRNOTAVAIL: return WSAEADDRNOTAVAIL;
        case ENETDOWN: return WSAENETDOWN;
        case ENETUNREACH: return WSAENETUNREACH;
        case ENETRESET: return WSAENETRESET;
        case ECONNABORTED: return WSAECONNABORTED;
        case ECONNRESET: return WSAECONNRESET;
        case ENOBUFS: case ENOMEM: return WSAENOBUFS;
        case EISCONN: return WSAEISCONN;
        case ENOTCONN: return WSAENOTCONN;
        case ESHUTDOWN: return WSAESHUTDOWN;
        case ETOOMANYREFS: return WSAETOOMANYREFS;
        case ETIMEDOUT: return WSAETIMEDOUT;
        case ECONNREFUSED: return WSAECONNREFUSED;
        case ELOOP: return WSAELOOP;
        case ENAMETOOLONG: return WSAENAMETOOLONG;
        case EHOSTDOWN: return WSAEHOSTDOWN;
        case EHOSTUNREACH: return WSAEHOSTUNREACH;
        default: return WSAEINVAL;
    }
}

int closesocket(SOCKET s) { return close(s); }

int ioctlsocket(SOCKET s, int64_t command, unsigned int* argument) {
    // The engine passes the Windows value of FIONBIO (0x8004667E) as a literal.
    if (command != 0x8004667ELL || !argument) {
        errno = EINVAL;
        return SOCKET_ERROR;
    }
    const int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0)
        return SOCKET_ERROR;
    return fcntl(s, F_SETFL, *argument ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) < 0 ? SOCKET_ERROR : 0;
}
