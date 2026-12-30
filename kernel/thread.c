/* Airlink OS - cooperative kernel threads.
 *
 * Threads are stackful coroutines scheduled at sleep/yield points. The desktop
 * UI runs on thread 0; long-running terminal commands run on worker threads.
 * Blocking functions (ktime_sleep_ms, network waits) yield to the scheduler, so
 * the desktop stays responsive while a command runs in the background.
 */
#include "kernel.h"

#define MAXTHREADS 16
#define STACK_SIZE (128 * 1024)

enum { TH_FREE = 0, TH_RUN = 1, TH_SLEEP = 2, TH_DEAD = 3 };

typedef struct {
    int used;
    int state;
    uint64_t rsp;
    uint64_t wake_tick;
    void (*fn)(void *);
    void *arg;
    void *stack;
    int is_main;
    char name[24];
} KThread;

static KThread threads[MAXTHREADS];
static int cur = 0;
static int sched_on = 0;

extern void thread_switch(uint64_t *old_rsp, uint64_t new_rsp);

void kthread_trampoline_c(void) {
    sti();
    KThread *t = &threads[cur];
    void (*fn)(void *) = t->fn;
    void *arg = t->arg;
    fn(arg);
    kthread_exit();
    for (;;) hlt();
}

void kthread_init(void) {
    memset(threads, 0, sizeof(threads));
    threads[0].used = 1;
    threads[0].state = TH_RUN;
    threads[0].is_main = 1;
    snprintf(threads[0].name, sizeof(threads[0].name), "desktop-session");
    cur = 0;
    sched_on = 1;
}

int kthread_active(void) { return sched_on; }

static int pick_next(void) {
    for (int i = 1; i <= MAXTHREADS; i++) {
        int idx = (cur + i) % MAXTHREADS;
        if (idx == cur) continue;
        if (!threads[idx].used || threads[idx].state == TH_DEAD) continue;
        if (threads[idx].state == TH_SLEEP) {
            if (get_ticks() < threads[idx].wake_tick) continue;
            threads[idx].state = TH_RUN;
        }
        return idx;
    }
    return -1;
}

void kthread_yield(void) {
    if (!sched_on) return;
    for (;;) {
        cli();
        if (threads[cur].state == TH_SLEEP && get_ticks() >= threads[cur].wake_tick)
            threads[cur].state = TH_RUN;
        int next = pick_next();
        if (next >= 0) {
            int prev = cur;
            cur = next;
            thread_switch(&threads[prev].rsp, threads[next].rsp);
            sti();
            return;
        }
        if (threads[cur].state == TH_SLEEP) {
            sti();
            hlt();
            cli();
            continue;
        }
        sti();
        return;
    }
}

void kthread_sleep_ms(uint32_t ms) {
    if (!sched_on) return;
    uint64_t ticks = (ms + 9) / 10;
    if (!ticks) ticks = 1;
    cli();
    threads[cur].state = TH_SLEEP;
    threads[cur].wake_tick = get_ticks() + ticks;
    sti();
    kthread_yield();
}

void kthread_exit(void) {
    if (!sched_on) { for (;;) hlt(); }
    cli();
    threads[cur].state = TH_DEAD;
    sti();
    for (;;) {
        kthread_yield();
        hlt();
    }
}

int kthread_spawn(const char *name, void (*fn)(void *), void *arg) {
    if (!sched_on) return -1;
    int slot = -1;
    for (int i = 1; i < MAXTHREADS; i++) {
        if (!threads[i].used || threads[i].state == TH_DEAD) { slot = i; break; }
    }
    if (slot < 0) return -1;
    if (threads[slot].stack) { kfree(threads[slot].stack); threads[slot].stack = NULL; }
    void *stack = kmalloc(STACK_SIZE);
    if (!stack) return -1;
    uint64_t top = ((uint64_t)stack + STACK_SIZE) & ~15ULL;
    uint64_t *ret_slot = (uint64_t *)(top - 16); /* 16-aligned return slot */
    *ret_slot = (uint64_t)(uintptr_t)&kthread_trampoline_c;
    uint64_t rsp = top - 16 - 48;
    for (int i = 0; i < 6; i++) ((uint64_t *)(uintptr_t)rsp)[i] = 0;
    KThread *t = &threads[slot];
    memset(t, 0, sizeof(*t));
    t->used = 1;
    t->state = TH_RUN;
    t->rsp = rsp;
    t->fn = fn;
    t->arg = arg;
    t->stack = stack;
    snprintf(t->name, sizeof(t->name), "%s", name);
    return 0;
}

int kthread_status(char *out, int max) {
    int pos = 0, live = 0;
    if (max > 0) out[0] = 0;
    for (int i = 0; i < MAXTHREADS; i++) {
        if (!threads[i].used || threads[i].state == TH_DEAD) continue;
        live++;
        if (pos < max - 48)
            pos += snprintf(out + pos, (size_t)(max - pos), "  %4d  %s\n", 100 + i, threads[i].name);
    }
    return live;
}
