#pragma once
/* Keep sub-notch movement so precision wheels work across successive messages. */
static int messagefilter_wheel_rows(int *remainder, int delta)
{
    int total = *remainder + delta;
    *remainder = total % 120;
    return -(total / 120);
}
