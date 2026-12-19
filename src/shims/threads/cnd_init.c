static int cnd_init(cnd_t *cond) {
    if (!cond) return __CCCC_THRD_ERROR;
    cond->__handle = NULL;
    return __cccc_ensure_cnd(cond) ? 0 : __CCCC_THRD_ERROR;
}
