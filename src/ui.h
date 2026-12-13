#pragma once
// düğme stilleri (GWLP_USERDATA içinde saklanır)
enum { BST_GRAY = 0, BST_GREEN, BST_RED, BST_WHITE, BST_TAB, BST_FILTER, BST_DROP, BST_DANGER, BST_BIGGRAY };
#define BSF_ON    0x100
#define BSF_PANEL 0x200
void BtnStyle(HWND b, int style, BOOL panelParent);
void BtnOn(HWND b, BOOL on);
