/*
 * selftest.h — Boot-time tests of our own library (kprintf, string, utf8, fonts) and of
 * memory management (pmm, heap, paging).
 */
#ifndef SELFTEST_H
#define SELFTEST_H

/* Runs the tests and prints the result; panics if any test fails. */
void selftest_run(void);

#endif
