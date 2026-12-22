/*
 * PlayStation app: the core's thread interface (pcsxr-threads.h) on papp threads.
 * The GPU renderer (gpulib's gpu_async.c) runs on core 1; the emulator stays on the
 * app's main thread (core 0). papp has no condition variables: scond = waiter count +
 * counting semaphore (a signal with no waiter is dropped, as pthread_cond_signal).
 * GPL-3.0-or-later (replaces pcsx-esp32's main/pcsx_threads.c).
 */
#include <stdlib.h>

#include "papp/papp.h"
#include "pcsxr-threads.h"

int pcsxr_sthread_core_count = 2;
bool psx_gpu_thread_off;                          /* psx_run.c: render on the main thread */
uint32_t psx_gpu_wait_us;                         /* main thread's waits for the GPU thread */

struct sthread { papp_thread_t *t; void (*fn)(void *); };
struct slock { papp_mutex_t *m; };
struct scond { papp_sem_t *sem; int waiters; };

void pcsxr_sthread_init(void) { }

static int thread_main(void *arg)
{
    struct sthread *t = arg;
    t->fn(NULL);
    return 0;
}

sthread_t *pcsxr_sthread_create(void (*fn)(void *), enum pcsxr_thread_type type)
{
    if (type != PCSXRT_GPU || psx_gpu_thread_off) return NULL;
    struct sthread *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->fn = fn;
    papp_thread_cfg_t cfg = { .name = "psx_gpu", .stack_size = 8192, .prio = PAPP_PRIO_NORMAL, .core = 1 };
    t->t = papp_thread_create(thread_main, t, &cfg);
    if (!t->t) {
        free(t);
        return NULL;
    }
    papp_log("PSX: GPU thread on core 1\n");
    return t;
}

void sthread_join(struct sthread *t)
{
    if (!t) return;
    papp_thread_join(t->t, PAPP_WAIT_FOREVER, NULL);
    free(t);
}

struct slock *slock_new(void)
{
    struct slock *l = malloc(sizeof(*l));
    if (l && !(l->m = papp_mutex_create(false))) {
        free(l);
        l = NULL;
    }
    return l;
}

void slock_free(struct slock *l)
{
    if (!l) return;
    papp_mutex_destroy(l->m);
    free(l);
}

static inline int core_id(void) { int id; __asm__ volatile("csrr %0, mhartid" : "=r"(id)); return id; }

void slock_lock(struct slock *l)
{
    if (core_id() == 0 && !papp_mutex_trylock(l->m, 0)) {
        int64_t t = papp_time_us();
        papp_mutex_lock(l->m);
        __atomic_fetch_add(&psx_gpu_wait_us, (uint32_t)(papp_time_us() - t), __ATOMIC_RELAXED);
        return;
    }
    if (core_id() != 0) papp_mutex_lock(l->m);
}

void slock_unlock(struct slock *l) { papp_mutex_unlock(l->m); }

struct scond *scond_new(void)
{
    struct scond *c = calloc(1, sizeof(*c));
    if (c && !(c->sem = papp_sem_create(0, 0x7fff))) {
        free(c);
        c = NULL;
    }
    return c;
}

void scond_free(struct scond *c)
{
    if (!c) return;
    papp_sem_destroy(c->sem);
    free(c);
}

/* Called with the lock held, as pthread_cond_wait */
void scond_wait(struct scond *c, struct slock *l)
{
    int64_t t = core_id() == 0 ? papp_time_us() : 0;
    __atomic_fetch_add(&c->waiters, 1, __ATOMIC_ACQ_REL);
    papp_mutex_unlock(l->m);
    papp_sem_take(c->sem, PAPP_WAIT_FOREVER);
    papp_mutex_lock(l->m);
    if (t) __atomic_fetch_add(&psx_gpu_wait_us, (uint32_t)(papp_time_us() - t), __ATOMIC_RELAXED);
}

void scond_signal(struct scond *c)
{
    int w = __atomic_load_n(&c->waiters, __ATOMIC_ACQUIRE);
    while (w > 0) {
        if (__atomic_compare_exchange_n(&c->waiters, &w, w - 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            papp_sem_give(c->sem);
            return;
        }
    }
}
