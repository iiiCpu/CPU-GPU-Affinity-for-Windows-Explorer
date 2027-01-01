#pragma once

// Dialog and control identifiers shared by shell.rc, the page implementation and the preview host.
#define IDD_DEVICE_AFFINITY_PAGE 101

#define IDC_CPU_GROUP 1001
// The dialog template hosts a hidden-then-replaced Static placeholder with this ID; at runtime it
// is replaced by the custom CpuView window (same ID).
#define IDC_CPU_VIEW 1002

#define IDC_THREADS_GROUP 1011
#define IDC_THREADS_LABEL 1012
#define IDC_THREADS_EDIT 1013
#define IDC_THREADS_HINT 1014

#define IDC_GPU_GROUP 1021
#define IDC_GPU_LABEL 1022
#define IDC_GPU_COMBO 1023

#define IDC_FOOTER 1031
