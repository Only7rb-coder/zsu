package com.zsu.zsu.ghostlock;

import com.zsu.zsu.ghostlock.IGhostlockCallback;
import com.zsu.zsu.ghostlock.IGhostlockStatusCallback;

interface IGhostlockUserService {
    void destroy() = 16777114;
    void runExploit(in byte[] profileBlob, @nullable String managerPackage,
        IGhostlockCallback callback, IGhostlockStatusCallback statusCallback) = 2;
}
