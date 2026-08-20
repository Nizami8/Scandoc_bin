#include <stdio.h>

#include "test_harness.h"

extern void test_vci_link_register(void);
extern void test_isotp_register(void);
extern void test_filters_register(void);
extern void test_logger_register(void);
extern void test_analyzer_register(void);
extern void test_kline_timing_register(void);
extern void test_storage_register(void);

int main(void)
{
    printf("VCI firmware host unit tests\n");
    test_vci_link_register();
    test_isotp_register();
    test_filters_register();
    test_logger_register();
    test_analyzer_register();
    test_kline_timing_register();
    test_storage_register();

    printf("\n%d tests, %d failures\n", test_harness_count(), test_harness_failures());
    return test_harness_failures() != 0 ? 1 : 0;
}
