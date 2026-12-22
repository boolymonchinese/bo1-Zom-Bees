package com.bo1zombies.port;

/** Called from native code (any thread) to get a read-only file descriptor for a game file; ownership passes to native. */
public interface FdOpener {
    int openFd(String relativePath);
}
