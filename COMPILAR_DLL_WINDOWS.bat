@echo off
echo ====================================================================
echo   MBM DYNAMIC DS - COMPILADOR AUTOMATICO DE DLL PARA FL STUDIO
echo ====================================================================
echo.

where cl >nul 2>nul
if %errorlevel%==0 (
    echo [1/2] Compilando MBM_Dynamic_DS.dll com Visual Studio C++ ^(cl.exe^)...
    cl /O2 /LD /std:c++17 VST2_DLL\MBMDynamicDS_VST2.cpp /Fe:MBM_Dynamic_DS.dll user32.lib gdi32.lib
    goto :done
)

where g++ >nul 2>nul
if %errorlevel%==0 (
    echo [1/2] Compilando MBM_Dynamic_DS.dll com MinGW-w64 ^(g++^)...
    g++ -O3 -shared -std=c++17 VST2_DLL\MBMDynamicDS_VST2.cpp -o MBM_Dynamic_DS.dll -lgdi32 -luser32 -static-libgcc -static-libstdc++
    goto :done
)

echo ERRO: Nenhum compilador C++ ^(Visual Studio cl.exe ou MinGW g++^) encontrado.
echo Instale o MSYS2/MinGW-w64 ou Visual Studio Community, ou use o arquivo
echo .github\workflows\compilar-dll.yml no GitHub para compilar a DLL na nuvem!
pause
exit /b 1

:done
if exist MBM_Dynamic_DS.dll (
    echo.
    echo [2/2] SUCESSO! Arquivo gerado: MBM_Dynamic_DS.dll
    echo.
    echo INSTALACAO NO FL STUDIO:
    echo   1. Copie MBM_Dynamic_DS.dll para: C:\Program Files\VstPlugins\
    echo   2. No FL Studio: Options ^> Manage Plugins ^> Find installed plugins
    echo   3. Adicione "MBM Dynamic DS" no Mixer ^(Effect^)!
) else (
    echo Falha na compilacao.
)
pause
