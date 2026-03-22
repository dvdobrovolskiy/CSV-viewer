#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "resource.h"

#define APP_CLASS_NAME L"CsvViewerWindowClass"
#define APP_TITLE_BASE L"CSV Viewer"
#define MAX_STATUS_TEXT 512
#define INITIAL_ROW_CAPACITY 1024
#define INITIAL_CELL_CAPACITY 8192
#define IDM_OPEN 1001
#define IDM_EXIT 1002

typedef struct CsvCell {
    const char *text;
    uint32_t length;
} CsvCell;

typedef struct CsvRow {
    uint32_t first_cell;
    uint32_t cell_count;
} CsvRow;

typedef struct CsvTable {
    char *buffer;
    size_t buffer_size;
    CsvRow *rows;
    uint32_t row_count;
    uint32_t row_capacity;
    CsvCell *cells;
    uint32_t cell_count;
    uint32_t cell_capacity;
    uint32_t max_columns;
    uint32_t *column_widths;
    wchar_t file_path[MAX_PATH];
} CsvTable;

typedef struct AppState {
    CsvTable table;
    HFONT font;
    int line_height;
    int char_width;
    int header_height;
    int row_header_chars;
    int row_header_width;
    int top_row;
    int left_col;
    int selected_row;
    int selected_col;
    wchar_t status_text[MAX_STATUS_TEXT];
} AppState;

static void sync_scrollbars(HWND hwnd, AppState *app);
static void update_metrics_for_window(HWND hwnd, AppState *app);
static void update_selection_status(HWND hwnd, AppState *app);

static void csv_table_reset(CsvTable *table) {
    free(table->buffer);
    free(table->rows);
    free(table->cells);
    free(table->column_widths);
    ZeroMemory(table, sizeof(*table));
}

static bool reserve_rows(CsvTable *table, uint32_t needed) {
    if (needed <= table->row_capacity) {
        return true;
    }
    uint32_t new_capacity = table->row_capacity ? table->row_capacity : INITIAL_ROW_CAPACITY;
    while (new_capacity < needed) {
        new_capacity *= 2;
    }
    CsvRow *rows = (CsvRow *)realloc(table->rows, (size_t)new_capacity * sizeof(CsvRow));
    if (!rows) {
        return false;
    }
    table->rows = rows;
    table->row_capacity = new_capacity;
    return true;
}

static bool reserve_cells(CsvTable *table, uint32_t needed) {
    if (needed <= table->cell_capacity) {
        return true;
    }
    uint32_t new_capacity = table->cell_capacity ? table->cell_capacity : INITIAL_CELL_CAPACITY;
    while (new_capacity < needed) {
        new_capacity *= 2;
    }
    CsvCell *cells = (CsvCell *)realloc(table->cells, (size_t)new_capacity * sizeof(CsvCell));
    if (!cells) {
        return false;
    }
    table->cells = cells;
    table->cell_capacity = new_capacity;
    return true;
}

static void set_status(AppState *app, const wchar_t *text) {
    wcsncpy(app->status_text, text, MAX_STATUS_TEXT - 1);
    app->status_text[MAX_STATUS_TEXT - 1] = L'\0';
}

static void refresh_window_title(HWND hwnd, AppState *app) {
    wchar_t title[MAX_STATUS_TEXT + 64];
    if (app->status_text[0]) {
        swprintf(title, sizeof(title) / sizeof(title[0]), L"%ls - %ls", APP_TITLE_BASE, app->status_text);
    } else {
        swprintf(title, sizeof(title) / sizeof(title[0]), L"%ls", APP_TITLE_BASE);
    }
    SetWindowTextW(hwnd, title);
}

static bool csv_cell_to_wide(const CsvCell *cell, wchar_t **out_text, int *out_length) {
    int wide_len = MultiByteToWideChar(CP_UTF8, 0, cell->text, (int)cell->length, NULL, 0);
    UINT code_page = CP_UTF8;
    if (wide_len <= 0) {
        wide_len = MultiByteToWideChar(CP_ACP, 0, cell->text, (int)cell->length, NULL, 0);
        code_page = CP_ACP;
    }
    if (wide_len < 0) {
        return false;
    }

    wchar_t *wide_text = (wchar_t *)malloc(((size_t)wide_len + 1) * sizeof(wchar_t));
    if (!wide_text) {
        return false;
    }

    int written = 0;
    if (wide_len > 0) {
        written = MultiByteToWideChar(code_page, 0, cell->text, (int)cell->length, wide_text, wide_len);
        if (written <= 0) {
            free(wide_text);
            return false;
        }
    }
    wide_text[wide_len] = L'\0';
    *out_text = wide_text;
    *out_length = wide_len;
    return true;
}

static bool add_cell(CsvTable *table, const char *text, uint32_t length) {
    if (!reserve_cells(table, table->cell_count + 1)) {
        return false;
    }
    table->cells[table->cell_count].text = text;
    table->cells[table->cell_count].length = length;
    table->cell_count += 1;
    return true;
}

static bool add_row(CsvTable *table, uint32_t first_cell, uint32_t cell_count) {
    if (!reserve_rows(table, table->row_count + 1)) {
        return false;
    }
    table->rows[table->row_count].first_cell = first_cell;
    table->rows[table->row_count].cell_count = cell_count;
    table->row_count += 1;
    if (cell_count > table->max_columns) {
        table->max_columns = cell_count;
    }
    return true;
}

static int digits_u32(uint32_t value) {
    int digits = 1;
    while (value >= 10) {
        value /= 10;
        digits += 1;
    }
    return digits;
}

static bool ensure_column_widths(CsvTable *table) {
    free(table->column_widths);
    table->column_widths = NULL;
    if (table->max_columns == 0) {
        return true;
    }

    table->column_widths = (uint32_t *)calloc(table->max_columns, sizeof(uint32_t));
    if (!table->column_widths) {
        return false;
    }

    for (uint32_t col = 0; col < table->max_columns; ++col) {
        uint32_t width = 8;
        uint32_t header_digits = digits_u32(col + 1);
        if (header_digits > width) {
            width = header_digits;
        }
        table->column_widths[col] = width;
    }

    for (uint32_t row_index = 0; row_index < table->row_count; ++row_index) {
        CsvRow row = table->rows[row_index];
        for (uint32_t col = 0; col < row.cell_count; ++col) {
            CsvCell cell = table->cells[row.first_cell + col];
            uint32_t width = cell.length;
            if (width > 120) {
                width = 120;
            }
            if (width > table->column_widths[col]) {
                table->column_widths[col] = width;
            }
        }
    }
    return true;
}

static bool parse_csv_buffer(CsvTable *table) {
    char *data = table->buffer;
    size_t size = table->buffer_size;
    if (!data) {
        return false;
    }

    uint32_t row_first_cell = 0;
    uint32_t row_cell_count = 0;
    char *field_start = data;
    bool in_quotes = false;
    char *write = data;
    char *read = data;
    char *end = data + size;

    while (read <= end) {
        char c = (read < end) ? *read : '\n';
        bool finish_row = false;

        if (in_quotes) {
            if (c == '"') {
                if ((read + 1) < end && read[1] == '"') {
                    *write++ = '"';
                    read += 2;
                    continue;
                }
                in_quotes = false;
                read += 1;
                continue;
            }

            if (read < end) {
                *write++ = c;
                read += 1;
                continue;
            }
        }

        if (read < end && c == '"' && write == field_start) {
            in_quotes = true;
            read += 1;
            continue;
        }

        if (c == ',' || c == ';' || c == '\t') {
        } else if (c == '\n' || c == '\r') {
            finish_row = true;
        } else if (read == end) {
            finish_row = true;
        } else {
            *write++ = c;
            read += 1;
            continue;
        }

        *write++ = '\0';
        if (!add_cell(table, field_start, (uint32_t)(write - field_start - 1))) {
            return false;
        }
        row_cell_count += 1;
        field_start = write;

        if (c == ',' || c == ';' || c == '\t') {
            read += 1;
        } else if (c == '\r') {
            read += 1;
            if (read < end && *read == '\n') {
                read += 1;
            }
        } else if (c == '\n') {
            read += 1;
        }

        if (finish_row) {
            bool is_single_empty_row = (row_cell_count == 1 && table->cells[row_first_cell].length == 0);
            bool is_last_empty = (read > end) || (read == end && size == 0);
            if (!(is_single_empty_row && is_last_empty && table->row_count > 0)) {
                if (!add_row(table, row_first_cell, row_cell_count)) {
                    return false;
                }
            } else {
                table->cell_count -= 1;
            }
            row_first_cell = table->cell_count;
            row_cell_count = 0;
            field_start = write;
        }
    }

    if (table->row_count == 0 && table->cell_count == 1 && table->cells[0].length == 0) {
        table->cell_count = 0;
    }

    return ensure_column_widths(table);
}

static bool load_file_bytes(const wchar_t *path, CsvTable *table) {
    FILE *file = _wfopen(path, L"rb");
    if (!file) {
        return false;
    }

    if (_fseeki64(file, 0, SEEK_END) != 0) {
        fclose(file);
        return false;
    }

    __int64 length = _ftelli64(file);
    if (length < 0) {
        fclose(file);
        return false;
    }

    if (_fseeki64(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return false;
    }

    char *buffer = (char *)malloc((size_t)length + 1);
    if (!buffer) {
        fclose(file);
        return false;
    }

    size_t read_count = fread(buffer, 1, (size_t)length, file);
    fclose(file);
    if (read_count != (size_t)length) {
        free(buffer);
        return false;
    }

    buffer[length] = '\0';
    table->buffer = buffer;
    table->buffer_size = (size_t)length;
    wcsncpy(table->file_path, path, MAX_PATH - 1);
    table->file_path[MAX_PATH - 1] = L'\0';
    return true;
}

static void update_metrics(AppState *app, HDC hdc) {
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    app->line_height = tm.tmHeight + tm.tmExternalLeading + 4;
    app->char_width = tm.tmAveCharWidth;
    app->header_height = app->line_height + 2;
    app->row_header_chars = digits_u32(app->table.row_count ? app->table.row_count : 1);
    app->row_header_width = (app->row_header_chars + 2) * app->char_width + 8;
}

static void update_metrics_for_window(HWND hwnd, AppState *app) {
    HDC hdc = GetDC(hwnd);
    if (!hdc) {
        return;
    }
    SelectObject(hdc, app->font);
    update_metrics(app, hdc);
    ReleaseDC(hwnd, hdc);
}

static int column_pixel_width(const AppState *app, uint32_t column_index) {
    uint32_t chars = 12;
    if (app->table.column_widths && column_index < app->table.max_columns) {
        chars = app->table.column_widths[column_index] + 2;
    }
    return (int)chars * app->char_width + 8;
}

static int total_table_width(const AppState *app) {
    int total = app->row_header_width;
    for (uint32_t col = 0; col < app->table.max_columns; ++col) {
        total += column_pixel_width(app, col);
    }
    return total;
}

static bool has_selection(const AppState *app) {
    return app->selected_row >= 0 &&
           app->selected_col >= 0 &&
           app->selected_row < (int)app->table.row_count &&
           app->selected_col < (int)app->table.max_columns;
}

static void clear_selection(AppState *app) {
    app->selected_row = -1;
    app->selected_col = -1;
}

static void ensure_selection_visible(HWND hwnd, AppState *app) {
    if (!has_selection(app)) {
        return;
    }

    update_metrics_for_window(hwnd, app);

    if (app->selected_row < app->top_row) {
        app->top_row = app->selected_row;
    }

    RECT rc;
    GetClientRect(hwnd, &rc);
    int client_height = rc.bottom - rc.top;
    int visible_rows = 1;
    if (app->line_height > 0) {
        visible_rows = (client_height - app->header_height) / app->line_height;
        if (visible_rows < 1) {
            visible_rows = 1;
        }
    }
    if (app->selected_row >= app->top_row + visible_rows) {
        app->top_row = app->selected_row - visible_rows + 1;
    }

    if (app->selected_col < app->left_col) {
        app->left_col = app->selected_col;
    }

    int x = app->row_header_width;
    int col = app->left_col;
    while (col < app->selected_col) {
        x += column_pixel_width(app, (uint32_t)col);
        col += 1;
    }

    while (col <= app->selected_col && x < rc.right) {
        x += column_pixel_width(app, (uint32_t)col);
        col += 1;
    }

    while (x > rc.right && app->left_col < app->selected_col) {
        x -= column_pixel_width(app, (uint32_t)app->left_col);
        app->left_col += 1;
    }
}

static void set_selection(HWND hwnd, AppState *app, int row, int col) {
    if (row < 0 || col < 0 || row >= (int)app->table.row_count || col >= (int)app->table.max_columns) {
        return;
    }
    app->selected_row = row;
    app->selected_col = col;
    ensure_selection_visible(hwnd, app);
    update_selection_status(hwnd, app);
    sync_scrollbars(hwnd, app);
    InvalidateRect(hwnd, NULL, TRUE);
}

static bool hit_test_cell(AppState *app, int x, int y, int *out_row, int *out_col) {
    if (app->line_height <= 0 || y < app->header_height || x < app->row_header_width) {
        return false;
    }

    int row = app->top_row + (y - app->header_height) / app->line_height;
    if (row < 0 || row >= (int)app->table.row_count) {
        return false;
    }

    int current_x = app->row_header_width;
    for (int col = app->left_col; col < (int)app->table.max_columns; ++col) {
        int width = column_pixel_width(app, (uint32_t)col);
        if (x >= current_x && x < current_x + width) {
            *out_row = row;
            *out_col = col;
            return true;
        }
        current_x += width;
    }

    return false;
}

static bool copy_selected_cell(HWND hwnd, AppState *app) {
    if (!has_selection(app)) {
        return false;
    }

    CsvRow row = app->table.rows[app->selected_row];
    CsvCell cell = { "", 0 };
    if (app->selected_col < (int)row.cell_count) {
        cell = app->table.cells[row.first_cell + (uint32_t)app->selected_col];
    }

    wchar_t *wide_text = NULL;
    int wide_len = 0;
    if (!csv_cell_to_wide(&cell, &wide_text, &wide_len)) {
        return false;
    }

    if (!OpenClipboard(hwnd)) {
        free(wide_text);
        return false;
    }

    bool ok = false;
    if (EmptyClipboard()) {
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, ((SIZE_T)wide_len + 1) * sizeof(wchar_t));
        if (memory) {
            wchar_t *target = (wchar_t *)GlobalLock(memory);
            if (target) {
                memcpy(target, wide_text, ((size_t)wide_len + 1) * sizeof(wchar_t));
                GlobalUnlock(memory);
                if (SetClipboardData(CF_UNICODETEXT, memory)) {
                    ok = true;
                    memory = NULL;
                }
            }
            if (memory) {
                GlobalFree(memory);
            }
        }
    }
    CloseClipboard();
    free(wide_text);
    return ok;
}

static void update_selection_status(HWND hwnd, AppState *app) {
    wchar_t status[MAX_STATUS_TEXT];
    if (!app->table.file_path[0]) {
        set_status(app, L"Press Ctrl+O, drag a file, or pass a CSV path as an argument.");
        refresh_window_title(hwnd, app);
        return;
    }

    if (has_selection(app)) {
        swprintf(
            status,
            MAX_STATUS_TEXT,
            L"%ls | %u rows, %u columns | cell R%d C%d",
            app->table.file_path,
            app->table.row_count,
            app->table.max_columns,
            app->selected_row + 1,
            app->selected_col + 1
        );
    } else {
        swprintf(
            status,
            MAX_STATUS_TEXT,
            L"%ls | %u rows, %u columns",
            app->table.file_path,
            app->table.row_count,
            app->table.max_columns
        );
    }
    set_status(app, status);
    refresh_window_title(hwnd, app);
}

static void sync_scrollbars(HWND hwnd, AppState *app) {
    update_metrics_for_window(hwnd, app);

    RECT rc;
    GetClientRect(hwnd, &rc);
    int client_width = rc.right - rc.left;
    int client_height = rc.bottom - rc.top;

    int visible_rows = 1;
    if (app->line_height > 0) {
        visible_rows = (client_height - app->header_height) / app->line_height;
        if (visible_rows < 1) {
            visible_rows = 1;
        }
    }

    SCROLLINFO vsi;
    ZeroMemory(&vsi, sizeof(vsi));
    vsi.cbSize = sizeof(vsi);
    vsi.fMask = SIF_PAGE | SIF_RANGE | SIF_POS;
    vsi.nMin = 0;
    vsi.nMax = app->table.row_count > 0 ? (int)app->table.row_count - 1 : 0;
    vsi.nPage = (UINT)visible_rows;
    if (app->top_row > vsi.nMax) {
        app->top_row = vsi.nMax;
    }
    if (app->top_row < 0) {
        app->top_row = 0;
    }
    vsi.nPos = app->top_row;
    SetScrollInfo(hwnd, SB_VERT, &vsi, TRUE);

    int visible_width = client_width;
    int total_width = total_table_width(app);
    int max_left = app->table.max_columns ? (int)app->table.max_columns - 1 : 0;
    if (app->left_col > max_left) {
        app->left_col = max_left;
    }
    if (app->left_col < 0) {
        app->left_col = 0;
    }

    int page_columns = 1;
    int used_width = app->row_header_width;
    for (uint32_t col = (uint32_t)app->left_col; col < app->table.max_columns; ++col) {
        used_width += column_pixel_width(app, col);
        if (used_width > visible_width) {
            break;
        }
        page_columns += 1;
    }

    SCROLLINFO hsi;
    ZeroMemory(&hsi, sizeof(hsi));
    hsi.cbSize = sizeof(hsi);
    hsi.fMask = SIF_PAGE | SIF_RANGE | SIF_POS;
    hsi.nMin = 0;
    hsi.nMax = max_left;
    hsi.nPage = (UINT)page_columns;
    hsi.nPos = app->left_col;
    SetScrollInfo(hwnd, SB_HORZ, &hsi, TRUE);

    if (total_width < client_width) {
        ShowScrollBar(hwnd, SB_HORZ, FALSE);
    } else {
        ShowScrollBar(hwnd, SB_HORZ, TRUE);
    }
}

static void paint_table(HWND hwnd, HDC hdc, AppState *app) {
    (void)hwnd;
    RECT rc;
    GetClientRect(hwnd, &rc);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    SelectObject(hdc, app->font);
    SetBkMode(hdc, TRANSPARENT);
    update_metrics(app, hdc);

    int top = app->header_height;
    int left = app->row_header_width;

    HBRUSH header_brush = CreateSolidBrush(RGB(242, 242, 242));
    HBRUSH selected_brush = CreateSolidBrush(RGB(209, 231, 255));
    HPEN grid_pen = CreatePen(PS_SOLID, 1, RGB(220, 220, 220));
    HPEN selected_pen = CreatePen(PS_SOLID, 2, RGB(0, 102, 204));
    HPEN old_pen = (HPEN)SelectObject(hdc, grid_pen);

    RECT corner = {0, top - app->header_height, app->row_header_width, top};
    FillRect(hdc, &corner, header_brush);
    Rectangle(hdc, corner.left, corner.top, corner.right, corner.bottom);

    int x = left;
    for (uint32_t col = (uint32_t)app->left_col; col < app->table.max_columns && x < rc.right; ++col) {
        int width = column_pixel_width(app, col);
        RECT cell = {x, top - app->header_height, x + width, top};
        FillRect(hdc, &cell, header_brush);
        Rectangle(hdc, cell.left, cell.top, cell.right, cell.bottom);

        wchar_t label[32];
        swprintf(label, 32, L"%u", col + 1);
        RECT text_rc = {cell.left + 4, cell.top + 2, cell.right - 4, cell.bottom - 2};
        DrawTextW(hdc, label, -1, &text_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        x += width;
    }

    int y = top;
    for (uint32_t row_index = (uint32_t)app->top_row; row_index < app->table.row_count && y < rc.bottom; ++row_index) {
        RECT row_header = {0, y, app->row_header_width, y + app->line_height};
        FillRect(hdc, &row_header, header_brush);
        Rectangle(hdc, row_header.left, row_header.top, row_header.right, row_header.bottom);

        wchar_t row_label[32];
        swprintf(row_label, 32, L"%u", row_index + 1);
        RECT row_text = {row_header.left + 4, row_header.top + 2, row_header.right - 4, row_header.bottom - 2};
        DrawTextW(hdc, row_label, -1, &row_text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        CsvRow row = app->table.rows[row_index];
        x = left;
        for (uint32_t col = (uint32_t)app->left_col; col < app->table.max_columns && x < rc.right; ++col) {
            int width = column_pixel_width(app, col);
            RECT cell = {x, y, x + width, y + app->line_height};
            bool is_selected = ((int)row_index == app->selected_row && (int)col == app->selected_col);
            if (is_selected) {
                FillRect(hdc, &cell, selected_brush);
            }
            Rectangle(hdc, cell.left, cell.top, cell.right, cell.bottom);
            if (is_selected) {
                HPEN previous_pen = (HPEN)SelectObject(hdc, selected_pen);
                MoveToEx(hdc, cell.left, cell.top, NULL);
                LineTo(hdc, cell.right - 1, cell.top);
                LineTo(hdc, cell.right - 1, cell.bottom - 1);
                LineTo(hdc, cell.left, cell.bottom - 1);
                LineTo(hdc, cell.left, cell.top);
                SelectObject(hdc, previous_pen);
            }

            if (col < row.cell_count) {
                CsvCell csv_cell = app->table.cells[row.first_cell + col];
                wchar_t *wide_text = NULL;
                int wide_len = 0;
                if (csv_cell_to_wide(&csv_cell, &wide_text, &wide_len)) {
                    RECT text_rc = {cell.left + 4, cell.top + 2, cell.right - 4, cell.bottom - 2};
                    DrawTextW(hdc, wide_text, wide_len, &text_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                    free(wide_text);
                }
            }

            x += width;
        }
        y += app->line_height;
    }

    SelectObject(hdc, old_pen);
    DeleteObject(grid_pen);
    DeleteObject(selected_pen);
    DeleteObject(header_brush);
    DeleteObject(selected_brush);
}

static void reset_view(AppState *app) {
    app->top_row = 0;
    app->left_col = 0;
    clear_selection(app);
}

static bool open_csv(HWND hwnd, AppState *app, const wchar_t *path) {
    CsvTable next = {0};
    if (!load_file_bytes(path, &next)) {
        set_status(app, L"Failed to open file.");
        refresh_window_title(hwnd, app);
        InvalidateRect(hwnd, NULL, TRUE);
        return false;
    }

    if (!parse_csv_buffer(&next)) {
        csv_table_reset(&next);
        set_status(app, L"Failed to parse CSV.");
        refresh_window_title(hwnd, app);
        InvalidateRect(hwnd, NULL, TRUE);
        return false;
    }

    csv_table_reset(&app->table);
    app->table = next;
    reset_view(app);
    if (app->table.row_count > 0 && app->table.max_columns > 0) {
        app->selected_row = 0;
        app->selected_col = 0;
    }

    update_selection_status(hwnd, app);
    sync_scrollbars(hwnd, app);
    InvalidateRect(hwnd, NULL, TRUE);
    return true;
}

static void choose_and_open_file(HWND hwnd, AppState *app) {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"CSV Files\0*.csv;*.tsv;*.txt\0All Files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    ofn.lpstrTitle = L"Open CSV File";

    if (GetOpenFileNameW(&ofn)) {
        open_csv(hwnd, app, path);
    }
}

static void scroll_vertical(HWND hwnd, AppState *app, WPARAM wParam) {
    SCROLLINFO si;
    ZeroMemory(&si, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    GetScrollInfo(hwnd, SB_VERT, &si);

    int pos = si.nPos;
    switch (LOWORD(wParam)) {
        case SB_LINEUP: pos -= 1; break;
        case SB_LINEDOWN: pos += 1; break;
        case SB_PAGEUP: pos -= (int)si.nPage; break;
        case SB_PAGEDOWN: pos += (int)si.nPage; break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
    }

    int max_pos = si.nMax - (int)si.nPage + 1;
    if (max_pos < 0) {
        max_pos = 0;
    }
    if (pos < 0) {
        pos = 0;
    }
    if (pos > max_pos) {
        pos = max_pos;
    }

    if (pos != app->top_row) {
        app->top_row = pos;
        sync_scrollbars(hwnd, app);
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

static void scroll_horizontal(HWND hwnd, AppState *app, WPARAM wParam) {
    SCROLLINFO si;
    ZeroMemory(&si, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    GetScrollInfo(hwnd, SB_HORZ, &si);

    int pos = si.nPos;
    switch (LOWORD(wParam)) {
        case SB_LINELEFT: pos -= 1; break;
        case SB_LINERIGHT: pos += 1; break;
        case SB_PAGELEFT: pos -= (int)si.nPage; break;
        case SB_PAGERIGHT: pos += (int)si.nPage; break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
    }

    int max_pos = si.nMax - (int)si.nPage + 1;
    if (max_pos < 0) {
        max_pos = 0;
    }
    if (pos < 0) {
        pos = 0;
    }
    if (pos > max_pos) {
        pos = max_pos;
    }

    if (pos != app->left_col) {
        app->left_col = pos;
        sync_scrollbars(hwnd, app);
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    AppState *app = (AppState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (message) {
        case WM_CREATE: {
            CREATESTRUCTW *create = (CREATESTRUCTW *)lParam;
            app = (AppState *)create->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
            DragAcceptFiles(hwnd, TRUE);
            update_metrics_for_window(hwnd, app);
            return 0;
        }
        case WM_SIZE:
            if (app) {
                sync_scrollbars(hwnd, app);
            }
            return 0;
        case WM_COMMAND:
            if (!app) {
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IDM_OPEN:
                    choose_and_open_file(hwnd, app);
                    return 0;
                case IDM_EXIT:
                    DestroyWindow(hwnd);
                    return 0;
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (app) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                app->top_row -= delta / WHEEL_DELTA * 3;
                if (app->top_row < 0) {
                    app->top_row = 0;
                }
                sync_scrollbars(hwnd, app);
                InvalidateRect(hwnd, NULL, TRUE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (app) {
                update_metrics_for_window(hwnd, app);
                int row = -1;
                int col = -1;
                if (hit_test_cell(app, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &row, &col)) {
                    SetFocus(hwnd);
                    set_selection(hwnd, app, row, col);
                }
            }
            return 0;
        case WM_LBUTTONDBLCLK:
            if (app) {
                update_metrics_for_window(hwnd, app);
                int row = -1;
                int col = -1;
                if (hit_test_cell(app, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &row, &col)) {
                    set_selection(hwnd, app, row, col);
                    copy_selected_cell(hwnd, app);
                }
            }
            return 0;
        case WM_COPY:
            if (app) {
                copy_selected_cell(hwnd, app);
            }
            return 0;
        case WM_VSCROLL:
            if (app) {
                scroll_vertical(hwnd, app, wParam);
            }
            return 0;
        case WM_HSCROLL:
            if (app) {
                scroll_horizontal(hwnd, app, wParam);
            }
            return 0;
        case WM_KEYDOWN:
            if (!app) {
                return 0;
            }
            switch (wParam) {
                case 'O':
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        choose_and_open_file(hwnd, app);
                    }
                    return 0;
                case 'C':
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        SendMessageW(hwnd, WM_COPY, 0, 0);
                    }
                    return 0;
                case VK_INSERT:
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        SendMessageW(hwnd, WM_COPY, 0, 0);
                        return 0;
                    }
                    return 0;
                case VK_UP:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row - 1, app->selected_col);
                        return 0;
                    }
                    app->top_row -= 1;
                    break;
                case VK_DOWN:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row + 1, app->selected_col);
                        return 0;
                    }
                    app->top_row += 1;
                    break;
                case VK_LEFT:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row, app->selected_col - 1);
                        return 0;
                    }
                    app->left_col -= 1;
                    break;
                case VK_RIGHT:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row, app->selected_col + 1);
                        return 0;
                    }
                    app->left_col += 1;
                    break;
                case VK_PRIOR:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row - 30, app->selected_col);
                        return 0;
                    }
                    app->top_row -= 30;
                    break;
                case VK_NEXT:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, app->selected_row + 30, app->selected_col);
                        return 0;
                    }
                    app->top_row += 30;
                    break;
                case VK_HOME:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, 0, 0);
                        return 0;
                    }
                    app->top_row = 0;
                    app->left_col = 0;
                    break;
                case VK_END:
                    if (has_selection(app)) {
                        set_selection(hwnd, app, (int)app->table.row_count - 1, app->selected_col);
                        return 0;
                    }
                    app->top_row = (int)app->table.row_count - 1;
                    break;
                default:
                    return 0;
            }
            sync_scrollbars(hwnd, app);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        case WM_DROPFILES:
            if (app) {
                HDROP drop = (HDROP)wParam;
                wchar_t path[MAX_PATH];
                if (DragQueryFileW(drop, 0, path, MAX_PATH)) {
                    open_csv(hwnd, app, path);
                }
                DragFinish(drop);
            }
            return 0;
        case WM_PAINT:
            if (app) {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(hwnd, &ps);
                paint_table(hwnd, hdc, app);
                EndPaint(hwnd, &ps);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev_instance, PWSTR cmd_line, int show_cmd) {
    (void)prev_instance;
    AppState app;
    ZeroMemory(&app, sizeof(app));
    set_status(&app, L"Press Ctrl+O, drag a file, or pass a CSV path as an argument.");

    app.font = CreateFontW(
        -16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, L"Consolas");
    if (!app.font) {
        return 1;
    }

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = APP_CLASS_NAME;
    wc.style = CS_DBLCLKS;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hIcon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);

    if (!RegisterClassW(&wc)) {
        DeleteObject(app.font);
        return 1;
    }

    HWND hwnd = CreateWindowExW(
        0,
        APP_CLASS_NAME,
        APP_TITLE_BASE,
        WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL,
        CW_USEDEFAULT, CW_USEDEFAULT, 1200, 720,
        NULL,
        NULL,
        instance,
        &app
    );

    if (!hwnd) {
        DeleteObject(app.font);
        return 1;
    }

    HICON large_icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    HICON small_icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (large_icon) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)large_icon);
    }
    if (small_icon) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)small_icon);
    }

    HMENU menu = CreateMenu();
    HMENU file_menu = CreatePopupMenu();
    AppendMenuW(file_menu, MF_STRING, IDM_OPEN, L"&Open...\tCtrl+O");
    AppendMenuW(file_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file_menu, MF_STRING, IDM_EXIT, L"E&xit");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)file_menu, L"&File");
    SetMenu(hwnd, menu);
    refresh_window_title(hwnd, &app);

    ShowWindow(hwnd, show_cmd);
    UpdateWindow(hwnd);

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        open_csv(hwnd, &app, argv[1]);
    }
    if (argv) {
        LocalFree(argv);
    }
    if (cmd_line && *cmd_line) {
        (void)cmd_line;
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    csv_table_reset(&app.table);
    DeleteObject(app.font);
    return 0;
}
