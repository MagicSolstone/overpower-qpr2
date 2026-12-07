/* Records what the game asks of the Xbox graphics library. */
#ifndef QPR2_D3D_TRACE_H
#define QPR2_D3D_TRACE_H

typedef struct {
    const char *name;
    int stack_args;
    int uses_ecx, uses_edx;
} D3DFunction;

extern const D3DFunction d3d_functions[];
extern const int d3d_function_count;

/* Called on entry to library function number `index`. Does nothing unless
 * QPR2_D3D_TRACE names a report file. */
void D3DTrace_Call(int index);

#endif
