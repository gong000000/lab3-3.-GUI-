/*
 * 8번: GTK+ 3 GUI 함수 연습
 *
 * gtk_init(), 창/박스/라벨/엔트리/버튼/체크버튼/콤보박스/진행표시줄,
 * 시그널 연결(g_signal_connect), CSS 스타일을 사용하는 예제이다.
 *
 * 사용법: ./bin/08_gtk_basic
 */
#include <gtk/gtk.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *entry;
    GtkWidget *greeting;
    GtkWidget *cheer;
    GtkWidget *progress;
    GtkWidget *count_label;
    GtkWidget *choice_label;
    GtkWidget *status;
    GtkWidget *greet_button;
    int greet_count;
} app_widgets_t;

static void update_status(app_widgets_t *app, const char *message) {
    gtk_label_set_text(GTK_LABEL(app->status), message);
}

static void on_greet_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    app_widgets_t *app = user_data;

    const char *name = gtk_entry_get_text(GTK_ENTRY(app->entry));
    if (name == NULL || *name == '\0') {
        gtk_label_set_text(GTK_LABEL(app->greeting), "이름을 입력해 주세요.");
        update_status(app, "엔트리가 비어 있습니다.");
        gtk_widget_grab_focus(app->entry);
        return;
    }

    char *markup = g_markup_printf_escaped(
        "<span size=\"large\"><b>%s</b> 님, 안녕하세요!</span>", name);
    gtk_label_set_markup(GTK_LABEL(app->greeting), markup);
    g_free(markup);

    app->greet_count++;
    char count_text[128];
    g_snprintf(count_text, sizeof(count_text), "인사한 횟수: %d회", app->greet_count);
    gtk_label_set_text(GTK_LABEL(app->count_label), count_text);

    double fraction = app->greet_count / 10.0;
    if (fraction > 1.0) {
        fraction = 1.0;
    }
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->progress), fraction);

    char progress_text[64];
    int shown_count = app->greet_count > 10 ? 10 : app->greet_count;
    g_snprintf(progress_text, sizeof(progress_text), "%d / 10", shown_count);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(app->progress), progress_text);

    if (app->greet_count == 10) {
        update_status(app, "10번 인사 완료! 진행표시줄이 가득 찼습니다.");
    } else {
        update_status(app, "시그널(clicked)이 콜백 함수로 전달되었습니다.");
    }
}

static void on_entry_activate(GtkEntry *entry, gpointer user_data) {
    (void)entry;
    on_greet_clicked(NULL, user_data);
}

static void on_cheer_toggled(GtkToggleButton *toggle, gpointer user_data) {
    app_widgets_t *app = user_data;
    if (gtk_toggle_button_get_active(toggle)) {
        gtk_label_set_text(GTK_LABEL(app->cheer), "오늘도 좋은 하루 되세요! 💪");
        update_status(app, "체크 버튼이 켜졌습니다.");
    } else {
        gtk_label_set_text(GTK_LABEL(app->cheer), "체크 버튼을 눌러 응원 메시지를 보세요.");
        update_status(app, "체크 버튼이 꺼졌습니다.");
    }
}

static void on_topic_changed(GtkComboBox *combo, gpointer user_data) {
    app_widgets_t *app = user_data;
    gchar *text = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo));
    if (text != NULL) {
        char message[256];
        g_snprintf(message, sizeof(message), "선택한 관심 분야: %s", text);
        gtk_label_set_text(GTK_LABEL(app->choice_label), message);
        g_free(text);
    }
}

static void on_about_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    app_widgets_t *app = user_data;

    const char *authors[] = {"류동엽 (20223154, 컴퓨터소프트웨어공학과)", NULL};
    GtkWidget *dialog = gtk_about_dialog_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dialog), "Lab3 GTK 실습");
    gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dialog), "1.0");
    gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dialog),
                                  "GTK+ 3 위젯과 시그널을 연습하는 예제 프로그램");
    gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dialog), authors);
    gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dialog), GTK_LICENSE_MIT_X11);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static void on_window_destroy(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    (void)user_data;
    gtk_main_quit();
}

static void load_css(void) {
    const char *css =
        ".title { font-size: 24px; font-weight: bold; color: #2b4c7e; }\n"
        ".subtitle { color: #5b6472; }\n"
        ".card { background-color: #f4f6fb; border-radius: 12px; padding: 14px; }\n"
        ".status { color: #5b6472; font-size: 12px; }\n";

    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static GtkWidget *make_label(const char *text, const char *css_class) {
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    if (css_class != NULL) {
        gtk_style_context_add_class(gtk_widget_get_style_context(label), css_class);
    }
    return label;
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    load_css();

    app_widgets_t app;
    app.greet_count = 0;

    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app.window), "Lab3 - GTK+ 3 실습");
    gtk_window_set_default_size(GTK_WINDOW(app.window), 540, 520);
    gtk_container_set_border_width(GTK_CONTAINER(app.window), 20);
    g_signal_connect(app.window, "destroy", G_CALLBACK(on_window_destroy), NULL);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_add(GTK_CONTAINER(app.window), box);

    GtkWidget *title = make_label("GTK+ 3 위젯 연습", "title");
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 0);

    GtkWidget *subtitle = make_label(
        "엔트리, 버튼, 체크 버튼, 콤보 박스, 진행표시줄을 사용해 봅니다.", "subtitle");
    gtk_box_pack_start(GTK_BOX(box), subtitle, FALSE, FALSE, 0);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "card");
    gtk_box_pack_start(GTK_BOX(box), card, FALSE, FALSE, 4);

    GtkWidget *entry_label = gtk_label_new("이름");
    gtk_label_set_xalign(GTK_LABEL(entry_label), 0.0f);
    gtk_box_pack_start(GTK_BOX(card), entry_label, FALSE, FALSE, 0);

    app.entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(app.entry), "이름을 입력하고 Enter 또는 버튼을 누르세요");
    gtk_entry_set_text(GTK_ENTRY(app.entry), "류동엽");
    g_signal_connect(app.entry, "activate", G_CALLBACK(on_entry_activate), &app);
    gtk_box_pack_start(GTK_BOX(card), app.entry, FALSE, FALSE, 0);

    GtkWidget *button_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(card), button_row, FALSE, FALSE, 0);

    app.greet_button = gtk_button_new_with_label("인사하기");
    g_signal_connect(app.greet_button, "clicked", G_CALLBACK(on_greet_clicked), &app);
    gtk_box_pack_start(GTK_BOX(button_row), app.greet_button, TRUE, TRUE, 0);

    GtkWidget *about_button = gtk_button_new_with_label("정보");
    g_signal_connect(about_button, "clicked", G_CALLBACK(on_about_clicked), &app);
    gtk_box_pack_start(GTK_BOX(button_row), about_button, FALSE, FALSE, 0);

    app.greeting = gtk_label_new("아직 인사하지 않았습니다.");
    gtk_label_set_xalign(GTK_LABEL(app.greeting), 0.0f);
    gtk_label_set_line_wrap(GTK_LABEL(app.greeting), TRUE);
    gtk_box_pack_start(GTK_BOX(box), app.greeting, FALSE, FALSE, 0);

    app.cheer = gtk_label_new("체크 버튼을 눌러 응원 메시지를 보세요.");
    gtk_label_set_xalign(GTK_LABEL(app.cheer), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), app.cheer, FALSE, FALSE, 0);

    GtkWidget *cheer_check = gtk_check_button_new_with_label("응원 메시지 보기");
    g_signal_connect(cheer_check, "toggled", G_CALLBACK(on_cheer_toggled), &app);
    gtk_box_pack_start(GTK_BOX(box), cheer_check, FALSE, FALSE, 0);

    GtkWidget *topic_label = gtk_label_new("관심 분야");
    gtk_label_set_xalign(GTK_LABEL(topic_label), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), topic_label, FALSE, FALSE, 0);

    GtkWidget *combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), "쓰레드");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), "소켓");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), "GUI");
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
    g_signal_connect(combo, "changed", G_CALLBACK(on_topic_changed), &app);
    gtk_box_pack_start(GTK_BOX(box), combo, FALSE, FALSE, 0);

    app.choice_label = gtk_label_new("선택한 관심 분야: 쓰레드");
    gtk_label_set_xalign(GTK_LABEL(app.choice_label), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), app.choice_label, FALSE, FALSE, 0);

    GtkWidget *progress_label = gtk_label_new("인사 진행도");
    gtk_label_set_xalign(GTK_LABEL(progress_label), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), progress_label, FALSE, FALSE, 0);

    app.progress = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(app.progress), TRUE);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(app.progress), "0 / 10");
    gtk_box_pack_start(GTK_BOX(box), app.progress, FALSE, FALSE, 0);

    app.count_label = gtk_label_new("인사한 횟수: 0회");
    gtk_label_set_xalign(GTK_LABEL(app.count_label), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), app.count_label, FALSE, FALSE, 0);

    GtkWidget *separator = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(box), separator, FALSE, FALSE, 4);

    app.status = make_label("준비되었습니다.", "status");
    gtk_box_pack_end(GTK_BOX(box), app.status, FALSE, FALSE, 0);

    gtk_widget_show_all(app.window);
    gtk_widget_grab_focus(app.entry);
    gtk_main();

    return 0;
}
