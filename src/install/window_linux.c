/* The window on Linux: Wayland, or X11 where no Wayland is. */
#include "install/window.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "install/view.h"
#include "shimmy/linux_backend.h"
#include "shimmy/render.h"

typedef struct {
    Wizard wizard;
    View view;
    Worker worker;
    const ShimmyLinuxBackend *system;
    ShimmyLinuxWindow *window;
    ShimmyRenderContext *letters;
    uint8_t *frame;
    int wake[2]; /* a pipe that ends the wait as a job is done */
    bool changed;
} Session;

static int text_width(void *context, int size, const char *text)
{
    const Session *session = context;
    uint8_t pixel[4] = {0};
    return shimmy_draw_text(session->letters, pixel, 1, 1, 2, 2, size, 0, text, 0); /* outside the one pixel */
}

static void wake(void *context)
{
    const Session *session = context;
    while (write(session->wake[1], "", 1) < 0 && errno == EINTR) {
    }
}

static void paint(Session *session)
{
    view_build(&session->view, &session->wizard);
    for (size_t i = 0; i < session->view.shape_count; i++) {
        const Shape *shape = &session->view.shapes[i];
        const ShimmyRect area = {shape->area.x, shape->area.y, shape->area.w, shape->area.h};
        if (shape->kind == SHAPE_TEXT) {
            (void)shimmy_draw_text(session->letters, session->frame, VIEW_WIDTH, VIEW_HEIGHT, area.x, area.y, shape->size, shape->colour,
                                   shape->text, 0);
        } else if (shape->kind == SHAPE_ROUND) {
            shimmy_draw_rounded_rect(session->frame, VIEW_WIDTH, VIEW_HEIGHT, area, shape->size, 0xFF000000U | shape->colour);
        } else {
            shimmy_draw_fill_rect(session->frame, VIEW_WIDTH, VIEW_HEIGHT, area, 0xFF000000U | shape->colour);
        }
    }
}

static void hover(Session *session, int x, int y)
{
    const Target *target = view_target(&session->view, x, y);
    Act act = target ? target->act : ACT_NONE;
    size_t index = target ? target->index : 0;
    session->changed = session->changed || act != session->wizard.hovered || index != session->wizard.hovered_index;
    session->wizard.hovered = act;
    session->wizard.hovered_index = index;
}

static void press(Session *session, const ShimmyLinuxEvent *event)
{
    const Target *target = view_target(&session->view, event->x, event->y);
    if (event->button != SHIMMY_BUTTON_PRIMARY) {
        return;
    }
    if (target) {
        wizard_act(&session->wizard, target->act, target->index);
        session->wizard.hovered = ACT_NONE;
    } else if (event->x < 250 && session->system->begin_move) {
        session->system->begin_move(session->window);
    }
}

static void press_key(Session *session, ShimmyLinuxKey key)
{
    Wizard *wizard = &session->wizard;
    if (key == SHIMMY_KEY_RETURN) {
        wizard_confirm(wizard);
    } else if (key == SHIMMY_KEY_ESCAPE) {
        wizard_escape(wizard);
    } else if (key == SHIMMY_KEY_BACKSPACE) {
        wizard_act(wizard, wizard->browsing ? ACT_UP : ACT_BACK, 0);
    } else if (key == SHIMMY_KEY_UP || key == SHIMMY_KEY_DOWN) {
        wizard->scroll += key == SHIMMY_KEY_UP ? -VIEW_WHEEL : VIEW_WHEEL;
    }
}

static void take_event(void *context, const ShimmyLinuxEvent *event)
{
    Session *session = context;
    if (event->type == SHIMMY_LEV_POINTER_MOTION) {
        hover(session, event->x, event->y);
        return;
    }
    session->changed = true;
    if (event->type == SHIMMY_LEV_CLOSE) {
        wizard_close(&session->wizard);
    } else if (event->type == SHIMMY_LEV_POINTER_BUTTON) {
        press(session, event);
    } else if (event->type == SHIMMY_LEV_SCROLL) {
        session->wizard.scroll += event->scroll * VIEW_WHEEL;
    } else if (event->type == SHIMMY_LEV_KEY) {
        press_key(session, event->key);
    }
}

/* Takes a finished job and starts the next one. */
static void turn_jobs(Session *session)
{
    Job next;
    const Job *done = worker_take(&session->worker);
    if (done) {
        wizard_finish_job(&session->wizard, done);
        session->changed = true;
    }
    while (wizard_next_job(&session->wizard, &next)) {
        session->changed = true;
        if (worker_start(&session->worker, &next)) {
            return;
        }
        job_run(&next); /* the machine gives no thread, so the window waits */
        wizard_finish_job(&session->wizard, &next);
    }
}

/* Sleeps until the display or a job has something. False when the display is gone. */
static bool wait_for_more(Session *session)
{
    ShimmyLinuxWait state = session->system->prepare_wait(session->window);
    struct pollfd sources[] = {{.fd = session->system->wait_fd(session->window), .events = POLLIN}, {.fd = session->wake[0], .events = POLLIN}};
    int ready = state == SHIMMY_WAIT_ERROR ? -1 : poll(sources, COUNT(sources), state == SHIMMY_WAIT_READY ? 0 : -1);
    if (state == SHIMMY_WAIT_ERROR || (ready < 0 && errno != EINTR)) {
        return false;
    }
    char bytes[16];
    while (ready > 0 && read(session->wake[0], bytes, sizeof bytes) > 0) {
    }
    return !(ready > 0 && (sources[0].revents & (POLLERR | POLLHUP | POLLNVAL))) && session->system->dispatch(session->window);
}

static int run(Session *session)
{
    session->changed = true;
    while (!session->wizard.quit) {
        turn_jobs(session);
        if (session->changed) {
            session->changed = false;
            paint(session);
            if (!session->system->present(session->window, session->frame, VIEW_WIDTH, VIEW_HEIGHT)) {
                return 1;
            }
        }
        if (!wait_for_more(session)) {
            (void)fputs("modinstaller: the display is gone\n", stderr);
            return 1;
        }
    }
    return 0;
}

/* Opens the window on the first display system that has one. */
static bool open_window(Session *session, ShimmyLinuxBackendCandidate *used)
{
    ShimmyLinuxBackendCandidate systems[SHIMMY_LINUX_MAX_CANDIDATES];
    const ShimmyLinuxWindowConfig config = {.title = "MoAExampleMods", .app_id = "modinstaller", .width = VIEW_WIDTH, .height = VIEW_HEIGHT,
                                            .on_event = take_event, .userdata = session};
    size_t count = shimmy_linux_default_candidates(systems, COUNT(systems));
    for (size_t i = 0; i < count; i++) {
        char reason[256] = "";
        session->system = systems[i].acquire(systems[i].ctx, reason, sizeof reason);
        session->window = session->system ? session->system->open(&config, reason, sizeof reason) : nullptr;
        if (session->window) {
            *used = systems[i];
            return true;
        }
        if (session->system) {
            systems[i].release(systems[i].ctx);
        }
        (void)fprintf(stderr, "modinstaller: no window on %s: %s\n", systems[i].name, reason);
    }
    return false;
}

static bool prepare(Session *session)
{
    char reason[256] = "";
    session->letters = shimmy_render_create(reason, sizeof reason);
    session->frame = calloc((size_t)VIEW_WIDTH * VIEW_HEIGHT, 4);
    if (!session->letters || !session->frame || pipe2(session->wake, O_NONBLOCK | O_CLOEXEC)) {
        (void)fprintf(stderr, "modinstaller: the window cannot be drawn: %s\n", *reason ? reason : strerror(errno));
        return false;
    }
    return true;
}

int window_run(const char *version)
{
    static Session session;
    ShimmyLinuxBackendCandidate used;
    session.view.measure = (Measure){text_width, &session};
    session.worker.notify = wake;
    session.worker.context = &session;
    wizard_start(&session.wizard, machine_here(), version);
    if (!prepare(&session) || !open_window(&session, &used)) {
        return 1;
    }
    int code = run(&session);
    session.system->close(session.window);
    used.release(used.ctx);
    if (session.worker.active && session.worker.job.converter) {
        (void)pthread_join(session.worker.thread, nullptr); /* a pack that is being written is written whole */
    }
    return code; /* the program ends here, and with it a job that only reads */
}
