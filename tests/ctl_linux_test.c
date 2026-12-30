#define _GNU_SOURCE
#include "os_linux_internal.h"
#include <assert.h>

uint64_t switchblade_mac_ctl_start(uint64_t, const uint8_t *, uint64_t);
uint64_t switchblade_mac_ctl_stop(uint64_t);

void gui2_linux_shell_post_menu(uint64_t host, int32_t a, int32_t b) {
    (void)host;
    (void)a;
    (void)b;
}

int main(void) {
    char dir[] = "/tmp/switchblade-ctl-XXXXXX";
    assert(mkdtemp(dir));
    char path[108];
    snprintf(path, sizeof(path), "%s/custom.sock", dir);
    int ready[2];
    assert(pipe(ready) == 0);
    pid_t owner = fork();
    assert(owner >= 0);
    if (owner == 0) {
        close(ready[0]);
        assert(switchblade_mac_ctl_start(0, (const uint8_t *)path, strlen(path)));
        assert(write(ready[1], "1", 1) == 1);
        alarm(10);
        pause();
        _exit(1);
    }
    close(ready[1]);
    char token;
    assert(read(ready[0], &token, 1) == 1);
    close(ready[0]);
    struct stat before, after;
    assert(stat(path, &before) == 0);
    uint64_t takeover = switchblade_mac_ctl_start(0, (const uint8_t *)path, strlen(path));
    assert(kill(owner, SIGKILL) == 0);
    assert(waitpid(owner, NULL, 0) == owner);
    assert(!takeover);
    assert(stat(path, &after) == 0 && before.st_ino == after.st_ino);
    assert(switchblade_mac_ctl_start(0, (const uint8_t *)path, strlen(path)));
    assert(switchblade_mac_ctl_stop(0));
    assert(rmdir(dir) == 0);
    return 0;
}
