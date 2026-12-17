#pragma once

void SetupBox3D();

// This module's interface factory (what the exported CreateInterface returns).
void *Box3D_CreateInterface( const char *pName, int *pReturnCode );
