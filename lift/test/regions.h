/* Memory areas that a test run may change. */
typedef struct { u32 addr, size; u8 *init, *result; } Region;
static Region regions[8];
static int nregions;
