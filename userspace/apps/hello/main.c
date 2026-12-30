/* Airlink OS - example native app */
#include "airlink_app.h"
#include <stdio.h>

int app_main(int argc, char **argv) {
    (void)argc; (void)argv;
    printf("Hello from a native Airlink app!\n");
    printf("Files in /:\n");
    /* list root directory */
    KDirEnt ents[64];
    int n = kfs_list("/", ents, 64);
    for (int i = 0; i < n; i++) {
        printf("  %s%s\n", ents[i].name, ents[i].isdir ? "/" : "");
    }
    return 0;
}