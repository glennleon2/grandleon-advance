/* C1's $1D23 uses the fixed-point integer byte, independent of field rounding. */
static int script_foot_y(const EventActor *e)
{
    return e->fixed_y ? (int)(e->fixed_y >> 4) : e->y;
}
