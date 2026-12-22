/* What MinGW's libraries leave out (see mingw_compat.h). Built only with that compiler. */
#include <initguid.h>
#include <d3d11_3.h>

const IID *qpr2_mingw_guids(void)
{
    return &IID_ID3D11Device3;
}
