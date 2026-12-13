//{{NO_DEPENDENCIES}}
// Resource của LÕI. Dải ID dành cho lõi:
//   resource (dialog, control, string, icon): 1000-1999 (IDR_MAINFRAME = 128 theo chuẩn MFC)
//   lệnh menu: 33000-33999
// Mỗi module có file .rc + *Res.h riêng với dải ID riêng (xem docs/ARCHITECTURE.md mục 8.2).
//
#define IDR_MAINFRAME                   128

// ---- Dialog
#define IDD_ABOUTBOX                    1000
#define IDD_SETTINGS_MODULES            1001
#define IDD_LOOKUP_EDITOR               1002
#define IDD_LOOKUP_ITEM                 1003
#define IDD_HISTORY                     1004
#define IDD_IMPORT                      1005
#define IDD_EXPORT                      1006
#define IDD_SEED                        1007
#define IDD_SETTINGS_GENERAL            1008
#define IDD_SETTINGS_SYNC               1009
#define IDD_CLOUD_PICK                  1010
#define IDD_SETTINGS_PROFILE            1011

// ---- Control
#define IDC_MODULE_LIST                 1100
#define IDC_MODULE_UP                   1101
#define IDC_MODULE_DOWN                 1102
#define IDC_ABOUT_VERSION               1103
#define IDC_ABOUT_DATADIR               1104
#define IDC_NAV_TREE                    1200
#define IDC_LOOKUP_LIST                 1110
#define IDC_LOOKUP_ADD                  1111
#define IDC_LOOKUP_EDIT                 1112
#define IDC_LOOKUP_DELETE               1113
#define IDC_LOOKUP_UP                   1114
#define IDC_LOOKUP_DOWN                 1115
#define IDC_HISTORY_LIST                1120
#define IDC_HISTORY_INFO                1121
#define IDC_IMP_INFO                    1130
#define IDC_IMP_MODULES                 1131
#define IDC_IMP_MERGE                   1132
#define IDC_IMP_REPLACE                 1133
#define IDC_IMP_REPORT                  1134
#define IDC_IMP_PREVIEW                 1135
#define IDC_EXP_MODULES                 1140
#define IDC_EXP_ARCHIVED                1141
#define IDC_EXP_HISTORY                 1142
#define IDC_SEED_INFO                   1150
#define IDC_SEED_LIST                   1151
#define IDC_GEN_TRAY                    1160
#define IDC_GEN_STARTUP                 1161
#define IDC_GEN_NOTIFY                  1162
#define IDC_GEN_AUTOBACKUP              1163
#define IDC_GEN_KEEP                    1164
#define IDC_GEN_INFO                    1165
#define IDC_GEN_BACKUPDIR               1166
#define IDC_SYNC_ENABLE                 1170
#define IDC_SYNC_URI                    1171
#define IDC_SYNC_LOADENV                1172
#define IDC_SYNC_SHOW                   1173
#define IDC_SYNC_DB                     1174
#define IDC_SYNC_TEST                   1175
#define IDC_SYNC_NOW                    1176
#define IDC_SYNC_STATUS                 1177
#define IDC_SYNC_PROXY                  1178
#define IDC_CLOUD_LIST                  1180
#define IDC_PF_NAME                     1190
#define IDC_PF_NICK                     1191
#define IDC_PF_BIRTH                    1192
#define IDC_PF_HEIGHT                   1193
#define IDC_PF_WEIGHT                   1194
#define IDC_PF_RESULT                   1195
#define IDC_CLOUD_INFO                  1181

// ---- Lệnh menu
#define ID_FILE_IMPORT_JSON             33001
#define ID_FILE_EXPORT_JSON             33002
#define ID_FILE_BACKUP                  33003
#define ID_FILE_RESTORE                 33004
#define ID_FILE_LOAD_SEED               33005
#define ID_FILE_CLOUD_SYNC              33006
#define ID_FILE_CLOUD_RESTORE           33007
#define ID_VIEW_DASHBOARD               33010
#define ID_VIEW_NAVPANE                 33011
#define ID_TOOLS_EXPORT_CSV             33020
#define ID_TOOLS_HISTORY                33021
#define ID_TOOLS_SETTINGS               33022
#define ID_HELP_OPEN_DATA_DIR           33030
#define ID_HELP_OPEN_LOG_DIR            33031
#define ID_WINDOW_CLOSE_TAB             33040
#define ID_WINDOW_CLOSE_ALL             33041
#define ID_INDICATOR_MODULE             33050
#define ID_INDICATOR_DB                 33051
#define ID_TRAY_OPEN                    33060
#define ID_APP_CHANGE_PIN               33063
#define ID_APP_HIDE_BADGE               33064
#define ID_TOOLS_TELEGRAM               33065

// Next default values for new objects
//
#ifdef APSTUDIO_INVOKED
#ifndef APSTUDIO_READONLY_SYMBOLS
#define _APS_NEXT_RESOURCE_VALUE        1002
#define _APS_NEXT_CONTROL_VALUE         1105
#define _APS_NEXT_SYMED_VALUE           1002
#define _APS_NEXT_COMMAND_VALUE         33052
#endif
#endif
