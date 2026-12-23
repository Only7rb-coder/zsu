package com.zsu.zsu.ghostlock;

oneway interface IGhostlockCallback {
    void onLog(String line);
    void onComplete(int exitCode, boolean timedOut);
}
