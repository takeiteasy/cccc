static int cnd_signal(cnd_t *cond) {
    pthread_cond_t *c = __cccc_ensure_cnd(cond);
    if (!c) return __CCCC_THRD_ERROR;
    return pthread_cond_signal(c) == 0 ? 0 : __CCCC_THRD_ERROR;
}
