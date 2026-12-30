/* The window on Windows. */
#include "install/window.h"

#include <stdio.h>

#include <windows.h>

#include <windowsx.h>

#include "install/view.h"

enum { MESSAGE_WAKE = WM_APP + 1, FONTS = 32, LETTERS_MOST = 256, DPI_ONE = 96 };

typedef struct {
    Wizard wizard;
    View view;
    Worker worker;
    HWND window;
    HDC canvas; /* the picture of the window, drawn before it shows */
    HBITMAP pixels;
    int dpi;
    HFONT fonts[FONTS]; /* by the height of the letters */
} Session;

static int scaled(const Session *session, int value) { return MulDiv(value, session->dpi, DPI_ONE); }

static int wide_text(const char *text, wchar_t out[static LETTERS_MOST])
{
    int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, out, LETTERS_MOST);
    return count > 0 ? count - 1 : 0;
}

static void use_font(Session *session, int size)
{
    HFONT *font = &session->fonts[size % FONTS];
    if (!*font) {
        *font = CreateFontW(-scaled(session, size), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    (void)SelectObject(session->canvas, *font);
}

static int text_width(void *context, int size, const char *text)
{
    Session *session = context;
    wchar_t wide[LETTERS_MOST];
    SIZE found = {0};
    use_font(session, size);
    (void)GetTextExtentPoint32W(session->canvas, wide, wide_text(text, wide), &found);
    return MulDiv(found.cx, DPI_ONE, session->dpi);
}

static COLORREF colour_of(uint32_t colour) { return RGB(colour >> 16 & 255, colour >> 8 & 255, colour & 255); }

static void paint_shape(Session *session, const Shape *shape)
{
    const RECT area = {scaled(session, shape->area.x), scaled(session, shape->area.y), scaled(session, shape->area.x + shape->area.w),
                       scaled(session, shape->area.y + shape->area.h)};
    if (shape->kind == SHAPE_TEXT) {
        wchar_t wide[LETTERS_MOST];
        int count = wide_text(shape->text, wide);
        use_font(session, shape->size);
        (void)SetTextColor(session->canvas, colour_of(shape->colour));
        (void)TextOutW(session->canvas, area.left, scaled(session, shape->area.y + shape->size * 4 / 5), wide, count);
        return;
    }
    (void)SetDCBrushColor(session->canvas, colour_of(shape->colour));
    if (shape->kind == SHAPE_BOX) {
        (void)FillRect(session->canvas, &area, GetStockObject(DC_BRUSH));
        return;
    }
    int corner = scaled(session, 2 * shape->size);
    (void)SelectObject(session->canvas, GetStockObject(DC_BRUSH));
    (void)SelectObject(session->canvas, GetStockObject(NULL_PEN));
    (void)RoundRect(session->canvas, area.left, area.top, area.right + 1, area.bottom + 1, corner, corner);
}

static void show(Session *session)
{
    view_build(&session->view, &session->wizard);
    for (size_t i = 0; i < session->view.shape_count; i++) {
        paint_shape(session, &session->view.shapes[i]);
    }
    (void)InvalidateRect(session->window, nullptr, FALSE);
}

/* Takes a finished job and starts the next one. */
static void turn_jobs(Session *session)
{
    Job next;
    const Job *done = worker_take(&session->worker);
    if (done) {
        wizard_finish_job(&session->wizard, done);
    }
    while (wizard_next_job(&session->wizard, &next)) {
        if (worker_start(&session->worker, &next)) {
            return;
        }
        job_run(&next); /* the machine gives no thread, so the window waits */
        wizard_finish_job(&session->wizard, &next);
    }
}

/* After anything that may have changed the wizard. */
static void refresh(Session *session)
{
    turn_jobs(session);
    if (session->wizard.quit) {
        (void)DestroyWindow(session->window);
    } else {
        show(session);
    }
}

static void wake(void *context)
{
    const Session *session = context;
    (void)PostMessageW(session->window, MESSAGE_WAKE, 0, 0);
}

static const Target *target_at(const Session *session, LPARAM place)
{
    return view_target(&session->view, MulDiv(GET_X_LPARAM(place), DPI_ONE, session->dpi), MulDiv(GET_Y_LPARAM(place), DPI_ONE, session->dpi));
}

static void hover(Session *session, LPARAM place)
{
    const Target *target = target_at(session, place);
    Act act = target ? target->act : ACT_NONE;
    size_t index = target ? target->index : 0;
    if (act != session->wizard.hovered || index != session->wizard.hovered_index) {
        session->wizard.hovered = act;
        session->wizard.hovered_index = index;
        show(session);
    }
}

static void press_key(Session *session, WPARAM key)
{
    Wizard *wizard = &session->wizard;
    if (key == VK_RETURN) {
        wizard_confirm(wizard);
    } else if (key == VK_ESCAPE) {
        wizard_escape(wizard);
    } else if (key == VK_BACK) {
        wizard_act(wizard, wizard->browsing ? ACT_UP : ACT_BACK, 0);
    } else if (key == VK_UP || key == VK_DOWN) {
        wizard->scroll += key == VK_UP ? -VIEW_WHEEL : VIEW_WHEEL;
    }
    refresh(session);
}

static void put_on_screen(const Session *session)
{
    PAINTSTRUCT paint;
    HDC screen = BeginPaint(session->window, &paint);
    (void)BitBlt(screen, 0, 0, scaled(session, VIEW_WIDTH), scaled(session, VIEW_HEIGHT), session->canvas, 0, 0, SRCCOPY);
    (void)EndPaint(session->window, &paint);
}

static LRESULT CALLBACK take_message(HWND window, UINT message, WPARAM first, LPARAM second)
{
    Session *session = (Session *)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (!session) {
        return DefWindowProcW(window, message, first, second);
    }
    switch (message) {
    case WM_PAINT:
        put_on_screen(session);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        hover(session, second);
        return 0;
    case WM_LBUTTONDOWN: {
        const Target *target = target_at(session, second);
        if (target) {
            wizard_act(&session->wizard, target->act, target->index);
            session->wizard.hovered = ACT_NONE;
            refresh(session);
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        session->wizard.scroll -= GET_WHEEL_DELTA_WPARAM(first) * VIEW_WHEEL / WHEEL_DELTA;
        show(session);
        return 0;
    case WM_KEYDOWN:
        press_key(session, first);
        return 0;
    case MESSAGE_WAKE:
        refresh(session);
        return 0;
    case WM_CLOSE:
        wizard_close(&session->wizard);
        refresh(session);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, first, second);
    }
}

static bool open_window(Session *session)
{
    const HINSTANCE program = GetModuleHandleW(nullptr);
    const WNDCLASSEXW kind = {.cbSize = sizeof kind, .lpfnWndProc = take_message, .hInstance = program,
                              .hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW), .lpszClassName = L"MoAExampleMods"};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    session->dpi = (int)GetDpiForSystem();
    RECT frame = {0, 0, scaled(session, VIEW_WIDTH), scaled(session, VIEW_HEIGHT)};
    if (!RegisterClassExW(&kind) || !AdjustWindowRectExForDpi(&frame, style, FALSE, 0, (UINT)session->dpi)) {
        return false;
    }
    session->window = CreateWindowExW(0, kind.lpszClassName, L"MoAExampleMods", style, CW_USEDEFAULT, CW_USEDEFAULT, frame.right - frame.left,
                                      frame.bottom - frame.top, nullptr, nullptr, program, nullptr);
    if (!session->window) {
        return false;
    }
    HDC screen = GetDC(session->window);
    session->canvas = CreateCompatibleDC(screen);
    session->pixels = CreateCompatibleBitmap(screen, scaled(session, VIEW_WIDTH), scaled(session, VIEW_HEIGHT));
    (void)ReleaseDC(session->window, screen);
    if (!session->canvas || !session->pixels) {
        return false;
    }
    (void)SelectObject(session->canvas, session->pixels);
    (void)SetBkMode(session->canvas, TRANSPARENT);
    (void)SetTextAlign(session->canvas, TA_LEFT | TA_BASELINE);
    return true;
}

/* A double click on the program opens a console for it alone, which only the command line needs. */
static void drop_own_console(void)
{
    DWORD programs[2];
    if (GetConsoleProcessList(programs, COUNT(programs)) == 1) {
        (void)FreeConsole();
    }
}

int window_run(const char *version)
{
    static Session session;
    session.view.measure = (Measure){text_width, &session};
    session.worker.notify = wake;
    session.worker.context = &session;
    wizard_start(&session.wizard, machine_here(), version);
    if (!open_window(&session)) {
        (void)fprintf(stderr, "modinstaller: no window opens: error %lu\n", GetLastError());
        return 1;
    }
    drop_own_console();
    (void)SetWindowLongPtrW(session.window, GWLP_USERDATA, (LONG_PTR)&session);
    show(&session);
    (void)ShowWindow(session.window, SW_SHOW);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        (void)TranslateMessage(&message);
        (void)DispatchMessageW(&message);
    }
    return 0; /* the program ends here, and with it a job that only reads. An install keeps the window open */
}
