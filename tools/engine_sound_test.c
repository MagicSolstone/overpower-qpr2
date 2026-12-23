/* Engine made of dials: engine_sound_test "DIALS" REVS LOAD COUNT prints samples; with no arguments it checks itself. */
#include "../src/decomp/engine_sound.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float out[48000 * 2];

int main(int argc, char **argv)
{
    static const char *kinds[] = { "", "firing=0 whine=80 air=10 pops=0", "knock=90 growl=90 cylinders=4 idle=700 top=3200",
        "strokes=2 rasp=100 idle=2200 top=13000", "cylinders=12 lumpy=100 rasp=100 growl=100 knock=100 whine=100 air=100 pops=100 top=24000",
        "firing=0 whine=0 air=0 pops=0 knock=0", "top=nan idle=99999999 cylinders=-4 volume=x", "cylinders=2 lumpy=100 idle=200" };
    EngineDials d;
    EngineSound s;
    unsigned k;
    int i, failed = 0;

    if (argc == 5) {
        EngineSound_Read(&d, argv[1]);
        EngineSound_Prepare(&d);
        EngineSound_Begin(&s);
        printf("%.9g\n", d.level);
        for (k = 0; (int)k < atoi(argv[4]); k += 128) {
            EngineSound_Render(&s, &d, atof(argv[2]), atof(argv[3]), out, 128);
            for (i = 0; i < 128; i++)
                printf("%.7g\n", out[i]);
        }
        return 0;
    }
    for (k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        double sum = 0, peak = 0;
        EngineSound_Read(&d, kinds[k]);
        EngineSound_Prepare(&d);
        EngineSound_Begin(&s);
        for (i = 0; i < 48000 * 2; i += 128)            /* up through the revs and back, on and off the throttle */
            EngineSound_Render(&s, &d, fabs(1.0 - i / 48000.0), i % 24000 < 12000, out + i, 128);
        for (i = 0; i < 48000 * 2; i++) {
            if (!(fabs(out[i]) < 80001.0)) {
                printf("FAIL %s: sample %d is %f\n", kinds[k], i, out[i]);
                return 1;
            }
            sum += (double)out[i] * out[i];
            peak = fabs(out[i]) > peak ? fabs(out[i]) : peak;
        }
        sum = sqrt(sum / (48000 * 2));
        printf("%-60s loudness %6.0f peak %6.0f\n", kinds[k], sum, peak);
        if (k == 5 ? sum > 1 : sum < 5000 || sum > 40000) {
            printf("FAIL: loudness\n");
            failed = 1;
        }
    }
    puts(failed ? "FAILED" : "OK");
    return failed;
}
