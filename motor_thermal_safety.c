#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>

/* Educational simulation only: no physical motor control. */
typedef struct {
    int temp, rpm, valid, rpm_valid, ready_t, ready_r, stopped, done, fan;
    long long last_t, last_r, fault_ms, trip_ms;
    const char *reason;
} Motor;
static Motor m = { .valid = 1, .rpm_valid = 1, .fan = 100, .fault_ms = -1,
                   .trip_ms = -1, .reason = "NONE" };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const char *scenario;
static long long start;
static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void sleep_ms(long long deadline) {
    struct timespec t = {deadline / 1000,
                         (deadline % 1000) * 1000000};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                           &t, NULL) == EINTR) {}
}
static int is(const char *s) { return strcmp(scenario, s) == 0; }
static void mark_fault(long long t) {
    if (m.fault_ms < 0) m.fault_ms = t;
}
/* The fan command is a percentage, not measured fan speed. */
static int cooling_command(int temp) {
    if (temp < 30) return 0;
    if (temp < 35) return 30;
    if (temp < 40) return 60;
    return 100;
}
static void *temperature(void *unused) {
    (void)unused;
    long long next = now_ms();
    for (;;) {
        pthread_mutex_lock(&lock);
        if (m.done) { pthread_mutex_unlock(&lock); break; }
        long long t = now_ms();
        if (!(is("stale") && t - start >= 500)) {
            m.temp = is("cool_off") ? 27 : is("cool_low") ? 30 :
                     is("cool_medium") ? 35 : is("cool_high") ? 40 :
                     is("warning") ? 75 : is("boundary_hot") ? 80 :
                     (is("overheat") && t-start >= 500 ? 85 : 45);
            m.valid = !(is("disconnect") && t-start >= 500);
            m.last_t = t; m.ready_t = 1;
            if (m.temp >= 80 || !m.valid) mark_fault(t);
        }
        pthread_mutex_unlock(&lock);
        next += 100; sleep_ms(next);
    }
    return NULL;
}
static void *speed(void *unused) {
    (void)unused;
    long long next = now_ms();
    for (;;) {
        pthread_mutex_lock(&lock);
        if (m.done) { pthread_mutex_unlock(&lock); break; }
        long long t = now_ms();
        m.rpm = is("boundary_rpm") ? 3000 :
            is("overspeed") && t-start >= 500 ? 3500 : 1500;
        m.rpm_valid = !(is("rpm_fault") && t-start >= 500);
        m.last_r = t; m.ready_r = 1;
        if (m.rpm > 3000 || !m.rpm_valid) mark_fault(t);
        pthread_mutex_unlock(&lock);
        next += 100; sleep_ms(next);
    }
    return NULL;
}
static void *safety(void *unused) {
    (void)unused;
    long long next = now_ms();
    for (;;) {
        pthread_mutex_lock(&lock);
        if (m.done) { pthread_mutex_unlock(&lock); break; }
        long long t = now_ms();
        const char *fault = NULL;
        if ((!m.ready_t || !m.ready_r) && t-start >= 2000) {
            fault = "STARTUP_TIMEOUT"; mark_fault(start+2000);
        } else if (m.ready_t && m.ready_r) {
            if (!m.valid || !m.rpm_valid) fault = "SENSOR_FAILURE";
            else if (t-m.last_t >= 2000 || t-m.last_r >= 2000) {
                fault = "HEARTBEAT_TIMEOUT";
                mark_fault((m.last_t < m.last_r ? m.last_t : m.last_r)+2000);
            } else if (m.temp >= 80) fault = "OVERHEAT";
            else if (m.rpm > 3000) fault = "OVERSPEED";
        }
        if (fault && !m.stopped) {
            mark_fault(t); m.stopped = 1;
            m.reason = fault; m.trip_ms = t;
        }
        m.fan = (m.stopped || !m.ready_t || !m.ready_r) ?
                100 : cooling_command(m.temp);
        pthread_mutex_unlock(&lock);
        next += 20; sleep_ms(next);
    }
    return NULL;
}
static void *logger(void *unused) {
    (void)unused;
    FILE *f = fopen("motor_data.csv", "w");
    if (f) fprintf(f, "ms,temp_c,rpm,state,reason,fan_pct\n");
    long long next = now_ms();
    for (;;) {
        pthread_mutex_lock(&lock);
        Motor s = m;
        pthread_mutex_unlock(&lock);
        if (s.done) break;
        const char *state = s.stopped ? "STOPPED" :
            !s.ready_t || !s.ready_r ? "INIT" :
            s.temp >= 70 ? "WARNING" : "RUNNING";
        long long elapsed = now_ms()-start;
        printf("%lld ms | %d C | %d RPM | %s | %s | Fan %d%%\n",
               elapsed, s.temp, s.rpm, state, s.reason, s.fan);
        if (f) fprintf(f, "%lld,%d,%d,%s,%s,%d\n",
                       elapsed, s.temp, s.rpm, state, s.reason, s.fan);
        next += 500; sleep_ms(next);
    }
    if (f) fclose(f);
    return NULL;
}
int main(int argc, char **argv) {
    scenario = argc > 1 ? argv[1] : "normal";
    if (!(is("normal") || is("warning") || is("overheat") ||
          is("overspeed") || is("disconnect") || is("stale") ||
          is("cool_off") || is("cool_low") || is("cool_medium") ||
          is("cool_high") || is("boundary_hot") || is("boundary_rpm") ||
          is("rpm_fault"))) {
        fprintf(stderr, "Invalid scenario\n"); return 2;
    }
    pthread_t th[4];
    void *(*tasks[])(void *) = {temperature, speed, safety, logger};
    start = now_ms();
    int n = 0;
    for (; n < 4; n++) {
        int err = pthread_create(&th[n], NULL, tasks[n], NULL);
        if (err) { fprintf(stderr, "Thread: %s\n", strerror(err)); break; }
    }
    if (n == 4) sleep_ms(start + 3000);
    pthread_mutex_lock(&lock);
    m.done = 1;
    pthread_mutex_unlock(&lock);
    for (int i=0; i<n; i++) pthread_join(th[i], NULL);
    if (n != 4) return 1;
    printf("RESULT scenario=%s state=%s reason=%s latency_ms=%lld fan_pct=%d\n",
           scenario, m.stopped ? "STOPPED" : m.temp >= 70 ? "WARNING" : "RUNNING",
           m.reason, m.stopped ? m.trip_ms-m.fault_ms : -1, m.fan);
    pthread_mutex_destroy(&lock);
    return 0;
}
