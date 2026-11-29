#include <stdio.h>
#include "../patches/messagefilter/wheel.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed at line %d\n", __LINE__); return 1; } } while (0)
int main(void)
{
    int partial = 0;
    CHECK(messagefilter_wheel_rows(&partial, 30) == 0);
    CHECK(messagefilter_wheel_rows(&partial, 30) == 0);
    CHECK(messagefilter_wheel_rows(&partial, 60) == -1 && partial == 0);
    CHECK(messagefilter_wheel_rows(&partial, -90) == 0);
    CHECK(messagefilter_wheel_rows(&partial, 30) == 0 && partial == -60);
    CHECK(messagefilter_wheel_rows(&partial, -60) == 1 && partial == 0);
    CHECK(messagefilter_wheel_rows(&partial, 360) == -3);
    CHECK(messagefilter_wheel_rows(&partial, -32768) == 273 && partial == -8);
    partial = 0; /* Closing the dialog discards any incomplete notch. */
    CHECK(messagefilter_wheel_rows(&partial, 120) == -1 && partial == 0);
    return 0;
}
