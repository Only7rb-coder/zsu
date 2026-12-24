package com.zsu.zsu.ghostlock.shizuku;

oneway interface ILSPrivilegeCallback {
    void onLog(String line);
    void onComplete(int exitCode);
}
