/* Airlink OS - example native app */
#include "kernel.h"

int hello_main(int argc, char **argv) {
    (void)argc; (void)argv;
    kprintf("Hello from a native Airlink app!\n");
    kprintf("Files in /:\n");
    /* list root directory */
    KDirEnt ents[64];
    int n = kfs_list("/", ents, 64);
    for (int i = 0; i < n; i++) {
        kprintf("  %s%s\n", ents[i].name, ents[i].isdir ? "/" : "");
    }
    return 0;
}