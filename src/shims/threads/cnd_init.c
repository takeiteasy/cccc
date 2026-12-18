int cnd_init(cnd_t *cond) {
    if (!cond) return 1;
    cond->__handle = NULL;
    return __cccc_ensure_cnd(cond) ? 0 : 1;
}
