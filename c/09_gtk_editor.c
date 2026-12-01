/*
 * 9번: GTK+ 3 파일 편집 프로그램
 *
 * - 새로 만들기 / 열기 / 저장 / 다른 이름으로 저장
 * - 잘라내기 / 복사 / 붙여넣기 / 모두 선택
 * - 줄 바꿈 보기 전환, 커서 위치 표시, 수정 여부 표시
 * - 저장하지 않은 변경 사항이 있으면 종료 전에 확인
 *
 * 사용법: ./bin/09_gtk_editor [파일]
 */
#include <gtk/gtk.h>
#include <string.h>

#define RESPONSE_REPLACE 100
#define RESPONSE_REPLACE_ALL 101

typedef struct {
    GtkWidget *window;
    GtkWidget *view;
    GtkTextBuffer *buffer;
    GtkWidget *status;
    GtkAccelGroup *accel_group;
    gchar *filename;
    char encoding[32];
} editor_t;

static editor_t app;

static void show_error(const char *message) {
    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(app.window), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
        GTK_BUTTONS_CLOSE, "%s", message);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static void update_title(void) {
    gchar *base = app.filename != NULL ? g_path_get_basename(app.filename)
                                       : g_strdup("제목 없음");
    gboolean modified = gtk_text_buffer_get_modified(app.buffer);

    gchar *title = g_strdup_printf("%s%s - GTK 편집기", base, modified ? " *" : "");
    gtk_window_set_title(GTK_WINDOW(app.window), title);

    g_free(title);
    g_free(base);
}

static void update_status(void) {
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(app.buffer, &cursor,
                                     gtk_text_buffer_get_insert(app.buffer));

    int line = gtk_text_iter_get_line(&cursor) + 1;
    int column = gtk_text_iter_get_line_offset(&cursor) + 1;
    gchar *base = app.filename != NULL ? g_path_get_basename(app.filename)
                                       : g_strdup("(저장 안 됨)");

    gchar *status = g_strdup_printf("줄 %d, 열 %d  |  %s  |  %s", line, column, base,
                                    app.encoding[0] != '\0' ? app.encoding : "UTF-8");
    gtk_label_set_text(GTK_LABEL(app.status), status);
    g_free(status);
    g_free(base);
}

static gboolean save_file(gboolean save_as);

static gboolean save_to_path(const char *path) {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(app.buffer, &start, &end);

    gchar *text = gtk_text_buffer_get_text(app.buffer, &start, &end, FALSE);
    GError *error = NULL;
    gboolean ok = g_file_set_contents(path, text, -1, &error);
    g_free(text);

    if (!ok) {
        gchar *message = g_strdup_printf("파일을 저장할 수 없습니다.\n%s",
                                         error != NULL ? error->message : "");
        show_error(message);
        g_free(message);
        if (error != NULL) {
            g_error_free(error);
        }
        return FALSE;
    }

    g_free(app.filename);
    app.filename = g_strdup(path);
    gtk_text_buffer_set_modified(app.buffer, FALSE);
    snprintf(app.encoding, sizeof(app.encoding), "UTF-8");
    update_title();
    update_status();
    return TRUE;
}

static gboolean save_file(gboolean save_as) {
    gchar *path = NULL;

    if (!save_as && app.filename != NULL) {
        path = g_strdup(app.filename);
    } else {
        GtkWidget *dialog = gtk_file_chooser_dialog_new(
            save_as ? "다른 이름으로 저장" : "저장", GTK_WINDOW(app.window),
            GTK_FILE_CHOOSER_ACTION_SAVE, "취소", GTK_RESPONSE_CANCEL,
            "저장", GTK_RESPONSE_ACCEPT, NULL);

        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
        if (app.filename != NULL) {
            gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(dialog), app.filename);
        } else {
            gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "제목 없음.txt");
        }

        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        }
        gtk_widget_destroy(dialog);
    }

    if (path == NULL) {
        return FALSE;
    }

    gboolean ok = save_to_path(path);
    g_free(path);
    return ok;
}

static gboolean confirm_discard(void) {
    if (!gtk_text_buffer_get_modified(app.buffer)) {
        return TRUE;
    }

    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(app.window), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_NONE, "저장하지 않은 변경 사항이 있습니다.\n저장할까요?");
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dialog), "저장하지 않으면 변경 내용이 사라집니다.");

    gtk_dialog_add_button(GTK_DIALOG(dialog), "취소", GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), "저장 안 함", GTK_RESPONSE_NO);
    gtk_dialog_add_button(GTK_DIALOG(dialog), "저장", GTK_RESPONSE_YES);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_YES);

    gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    if (response == GTK_RESPONSE_YES) {
        return save_file(FALSE);
    }
    return response == GTK_RESPONSE_NO;
}

static void load_file(const char *path) {
    gchar *contents = NULL;
    gsize length = 0;
    GError *error = NULL;

    if (!g_file_get_contents(path, &contents, &length, &error)) {
        gchar *message = g_strdup_printf("파일을 열 수 없습니다.\n%s",
                                         error != NULL ? error->message : "");
        show_error(message);
        g_free(message);
        if (error != NULL) {
            g_error_free(error);
        }
        return;
    }

    if (!g_utf8_validate(contents, (gssize)length, NULL)) {
        const char *codesets[] = {"CP949", "EUC-KR", "ISO-8859-1"};
        const char *used_codeset = NULL;
        gchar *converted = NULL;
        gsize bytes_written = 0;

        for (size_t i = 0; i < G_N_ELEMENTS(codesets); i++) {
            GError *conversion_error = NULL;
            gsize bytes_read = 0;
            converted = g_convert(contents, (gssize)length, "UTF-8", codesets[i],
                                  &bytes_read, &bytes_written, &conversion_error);
            if (converted != NULL) {
                used_codeset = codesets[i];
                if (conversion_error != NULL) {
                    g_error_free(conversion_error);
                }
                break;
            }
            if (conversion_error != NULL) {
                g_error_free(conversion_error);
            }
        }

        if (converted == NULL) {
            show_error("텍스트 인코딩을 UTF-8로 변환할 수 없습니다.");
            g_free(contents);
            return;
        }

        g_free(contents);
        contents = converted;
        length = bytes_written;
        snprintf(app.encoding, sizeof(app.encoding), "%s → UTF-8", used_codeset);
    } else {
        snprintf(app.encoding, sizeof(app.encoding), "UTF-8");
    }

    gtk_text_buffer_set_text(app.buffer, contents, (gint)length);
    gtk_text_buffer_set_modified(app.buffer, FALSE);
    g_free(app.filename);
    app.filename = g_strdup(path);
    g_free(contents);

    update_title();
    update_status();
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(app.buffer, &start);
    gtk_text_buffer_place_cursor(app.buffer, &start);
}

static void on_new(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;

    if (!confirm_discard()) {
        return;
    }

    gtk_text_buffer_set_text(app.buffer, "", 0);
    gtk_text_buffer_set_modified(app.buffer, FALSE);
    g_free(app.filename);
    app.filename = NULL;
    snprintf(app.encoding, sizeof(app.encoding), "UTF-8");
    update_title();
    update_status();
}

static void on_open(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;

    if (!confirm_discard()) {
        return;
    }

    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "파일 열기", GTK_WINDOW(app.window), GTK_FILE_CHOOSER_ACTION_OPEN,
        "취소", GTK_RESPONSE_CANCEL, "열기", GTK_RESPONSE_ACCEPT, NULL);

    GtkFileFilter *text_filter = gtk_file_filter_new();
    gtk_file_filter_set_name(text_filter, "텍스트 파일");
    gtk_file_filter_add_pattern(text_filter, "*.txt");
    gtk_file_filter_add_pattern(text_filter, "*.md");
    gtk_file_filter_add_mime_type(text_filter, "text/plain");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), text_filter);

    GtkFileFilter *all_filter = gtk_file_filter_new();
    gtk_file_filter_set_name(all_filter, "모든 파일");
    gtk_file_filter_add_pattern(all_filter, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), all_filter);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        if (path != NULL) {
            load_file(path);
            g_free(path);
        }
    }
    gtk_widget_destroy(dialog);
}

static void on_save(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    save_file(FALSE);
}

static void on_save_as(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    save_file(TRUE);
}

static void on_quit(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    if (confirm_discard()) {
        gtk_main_quit();
    }
}

static gboolean on_delete_event(GtkWidget *widget, GdkEvent *event, gpointer data) {
    (void)widget;
    (void)event;
    (void)data;
    return confirm_discard() ? FALSE : TRUE;
}

static void on_about(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;

    const char *authors[] = {"류동엽 (20223154, 컴퓨터소프트웨어공학과)", NULL};
    GtkWidget *dialog = gtk_about_dialog_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app.window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dialog), "Lab3 GTK 편집기");
    gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dialog), "1.0");
    gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dialog),
                                  "GTK+ 3로 만든 간단한 텍스트 파일 편집기");
    gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dialog), authors);
    gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dialog), GTK_LICENSE_MIT_X11);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static void on_cut(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    GtkClipboard *clipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_text_buffer_cut_clipboard(app.buffer, clipboard, TRUE);
}

static void on_copy(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    GtkClipboard *clipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_text_buffer_copy_clipboard(app.buffer, clipboard);
}

static void on_paste(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    GtkClipboard *clipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_text_buffer_paste_clipboard(app.buffer, clipboard, NULL, TRUE);
}

static void on_select_all(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(app.buffer, &start, &end);
    gtk_text_buffer_select_range(app.buffer, &start, &end);
}

static gboolean find_and_select(const char *needle) {
    if (needle == NULL || *needle == '\0') {
        return FALSE;
    }

    GtkTextIter start;
    GtkTextIter match_start;
    GtkTextIter match_end;

    gtk_text_buffer_get_iter_at_mark(app.buffer, &start,
                                     gtk_text_buffer_get_insert(app.buffer));

    GtkTextIter selection_start;
    GtkTextIter selection_end;
    if (gtk_text_buffer_get_selection_bounds(app.buffer, &selection_start, &selection_end)) {
        start = selection_end;
    }

    gboolean found = gtk_text_iter_forward_search(&start, needle, 0,
                                                  &match_start, &match_end, NULL);
    if (!found) {
        GtkTextIter begin;
        gtk_text_buffer_get_start_iter(app.buffer, &begin);
        found = gtk_text_iter_forward_search(&begin, needle, 0,
                                             &match_start, &match_end, NULL);
    }
    if (!found) {
        return FALSE;
    }

    gtk_text_buffer_select_range(app.buffer, &match_start, &match_end);
    GtkTextMark *mark = gtk_text_buffer_create_mark(app.buffer, NULL, &match_start, FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(app.view), mark);
    gtk_text_buffer_delete_mark(app.buffer, mark);
    return TRUE;
}

static gboolean replace_current(const char *needle, const char *replacement) {
    GtkTextIter start;
    GtkTextIter end;

    if (!gtk_text_buffer_get_selection_bounds(app.buffer, &start, &end)) {
        if (!find_and_select(needle)) {
            return FALSE;
        }
        gtk_text_buffer_get_selection_bounds(app.buffer, &start, &end);
    }

    gchar *selected = gtk_text_buffer_get_text(app.buffer, &start, &end, FALSE);
    gboolean matches = (strcmp(selected, needle) == 0);
    g_free(selected);

    if (matches) {
        gtk_text_buffer_begin_user_action(app.buffer);
        gtk_text_buffer_delete(app.buffer, &start, &end);
        gtk_text_buffer_insert(app.buffer, &start, replacement, -1);
        gtk_text_buffer_end_user_action(app.buffer);
    }

    find_and_select(needle);
    return matches;
}

static int replace_all_text(const char *needle, const char *replacement) {
    if (needle == NULL || *needle == '\0') {
        return 0;
    }

    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(app.buffer, &start, &end);
    gchar *text = gtk_text_buffer_get_text(app.buffer, &start, &end, FALSE);

    GString *result = g_string_new(NULL);
    const char *cursor = text;
    size_t needle_length = strlen(needle);
    int count = 0;

    for (;;) {
        const char *found = strstr(cursor, needle);
        if (found == NULL) {
            break;
        }
        g_string_append_len(result, cursor, (gssize)(found - cursor));
        g_string_append(result, replacement);
        cursor = found + needle_length;
        count++;
    }
    g_string_append(result, cursor);

    if (count > 0) {
        gtk_text_buffer_set_text(app.buffer, result->str, -1);
        gtk_text_buffer_set_modified(app.buffer, TRUE);
    }

    g_string_free(result, TRUE);
    g_free(text);
    return count;
}

static void on_find(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;

    GtkWidget *dialog = gtk_dialog_new_with_buttons(
        "찾기", GTK_WINDOW(app.window), GTK_DIALOG_MODAL,
        "닫기", GTK_RESPONSE_CLOSE, "찾기", GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_container_add(GTK_CONTAINER(content), box);

    GtkWidget *label = gtk_label_new("찾을 문자열:");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);

    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);

    gtk_widget_show_all(dialog);
    gtk_widget_grab_focus(entry);

    for (;;) {
        gint response = gtk_dialog_run(GTK_DIALOG(dialog));
        if (response == GTK_RESPONSE_CLOSE || response == GTK_RESPONSE_DELETE_EVENT) {
            break;
        }
        if (response == GTK_RESPONSE_ACCEPT) {
            const char *needle = gtk_entry_get_text(GTK_ENTRY(entry));
            if (find_and_select(needle)) {
                update_status();
            } else {
                gtk_label_set_text(GTK_LABEL(app.status), "찾을 문자열이 없습니다.");
            }
        }
    }

    gtk_widget_destroy(dialog);
    gtk_widget_grab_focus(app.view);
}

static void on_replace(GtkWidget *widget, gpointer data) {
    (void)widget;
    (void)data;

    GtkWidget *dialog = gtk_dialog_new_with_buttons(
        "바꾸기", GTK_WINDOW(app.window), GTK_DIALOG_MODAL,
        "닫기", GTK_RESPONSE_CLOSE,
        "모두 바꾸기", RESPONSE_REPLACE_ALL,
        "바꾸기", RESPONSE_REPLACE,
        "찾기", GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
    gtk_container_add(GTK_CONTAINER(content), grid);

    GtkWidget *find_label = gtk_label_new("찾을 문자열:");
    GtkWidget *replace_label = gtk_label_new("바꿀 문자열:");
    gtk_label_set_xalign(GTK_LABEL(find_label), 0.0f);
    gtk_label_set_xalign(GTK_LABEL(replace_label), 0.0f);

    GtkWidget *find_entry = gtk_entry_new();
    GtkWidget *replace_entry = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(find_entry), TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(replace_entry), TRUE);

    gtk_grid_attach(GTK_GRID(grid), find_label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), find_entry, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), replace_label, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), replace_entry, 1, 1, 1, 1);

    gtk_widget_show_all(dialog);
    gtk_widget_grab_focus(find_entry);

    for (;;) {
        gint response = gtk_dialog_run(GTK_DIALOG(dialog));
        if (response == GTK_RESPONSE_CLOSE || response == GTK_RESPONSE_DELETE_EVENT) {
            break;
        }

        const char *needle = gtk_entry_get_text(GTK_ENTRY(find_entry));
        const char *replacement = gtk_entry_get_text(GTK_ENTRY(replace_entry));

        if (response == GTK_RESPONSE_ACCEPT) {
            if (find_and_select(needle)) {
                update_status();
            } else {
                gtk_label_set_text(GTK_LABEL(app.status), "찾을 문자열이 없습니다.");
            }
        } else if (response == RESPONSE_REPLACE) {
            if (replace_current(needle, replacement)) {
                update_status();
            } else {
                gtk_label_set_text(GTK_LABEL(app.status), "바꿀 문자열을 찾지 못했습니다.");
            }
        } else if (response == RESPONSE_REPLACE_ALL) {
            int count = replace_all_text(needle, replacement);
            gchar *message = g_strdup_printf("모두 %d곳을 바꾸었습니다.", count);
            gtk_label_set_text(GTK_LABEL(app.status), message);
            g_free(message);
        }
    }

    gtk_widget_destroy(dialog);
    gtk_widget_grab_focus(app.view);
}

static void on_wrap_toggled(GtkCheckMenuItem *item, gpointer data) {
    (void)data;
    gboolean active = gtk_check_menu_item_get_active(item);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(app.view),
                                active ? GTK_WRAP_WORD_CHAR : GTK_WRAP_NONE);
}

static void on_buffer_changed(GtkTextBuffer *buffer, gpointer data) {
    (void)buffer;
    (void)data;
    update_title();
    update_status();
}

static void on_modified_changed(GtkTextBuffer *buffer, gpointer data) {
    (void)buffer;
    (void)data;
    update_title();
}

static void on_mark_set(GtkTextBuffer *buffer, GtkTextIter *location,
                        GtkTextMark *mark, gpointer data) {
    (void)buffer;
    (void)location;
    (void)data;
    if (mark == gtk_text_buffer_get_insert(app.buffer)) {
        update_status();
    }
}

static GtkWidget *add_menu_item(GtkWidget *menu, const char *label,
                                GCallback callback, guint key,
                                GdkModifierType modifiers) {
    GtkWidget *item = gtk_menu_item_new_with_label(label);
    if (key != 0) {
        gtk_widget_add_accelerator(item, "activate", app.accel_group, key,
                                   modifiers, GTK_ACCEL_VISIBLE);
    }
    g_signal_connect(item, "activate", callback, NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    return item;
}

static GtkWidget *make_menu(GtkWidget *menu_bar, const char *label) {
    GtkWidget *item = gtk_menu_item_new_with_label(label);
    GtkWidget *menu = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), menu);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu_bar), item);
    return menu;
}

static void add_tool_button(GtkWidget *toolbar, const char *icon_name,
                            const char *label, GCallback callback) {
    GtkWidget *icon = gtk_image_new_from_icon_name(icon_name, GTK_ICON_SIZE_LARGE_TOOLBAR);
    GtkToolItem *button = gtk_tool_button_new(icon, label);
    g_signal_connect(button, "clicked", callback, NULL);
    gtk_toolbar_insert(GTK_TOOLBAR(toolbar), button, -1);
}

static void load_css(void) {
    const char *css =
        "textview text { font-family: \"DejaVu Sans Mono\", \"Consolas\", monospace;"
        " font-size: 11pt; }\n"
        ".status { color: #4b5563; font-size: 12px; }\n";

    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    load_css();

    memset(&app, 0, sizeof(app));
    snprintf(app.encoding, sizeof(app.encoding), "UTF-8");

    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(app.window), 900, 640);
    gtk_window_set_icon_name(GTK_WINDOW(app.window), "accessories-text-editor");
    g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    g_signal_connect(app.window, "delete-event", G_CALLBACK(on_delete_event), NULL);

    app.accel_group = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(app.window), app.accel_group);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(app.window), box);

    GtkWidget *menu_bar = gtk_menu_bar_new();
    gtk_box_pack_start(GTK_BOX(box), menu_bar, FALSE, FALSE, 0);

    GtkWidget *file_menu = make_menu(menu_bar, "파일");
    add_menu_item(file_menu, "새로 만들기", G_CALLBACK(on_new), GDK_KEY_n, GDK_CONTROL_MASK);
    add_menu_item(file_menu, "열기", G_CALLBACK(on_open), GDK_KEY_o, GDK_CONTROL_MASK);
    add_menu_item(file_menu, "저장", G_CALLBACK(on_save), GDK_KEY_s, GDK_CONTROL_MASK);
    add_menu_item(file_menu, "다른 이름으로 저장", G_CALLBACK(on_save_as), GDK_KEY_s,
                  GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    gtk_menu_shell_append(GTK_MENU_SHELL(file_menu), gtk_separator_menu_item_new());
    add_menu_item(file_menu, "종료", G_CALLBACK(on_quit), GDK_KEY_q, GDK_CONTROL_MASK);

    GtkWidget *edit_menu = make_menu(menu_bar, "편집");
    add_menu_item(edit_menu, "잘라내기", G_CALLBACK(on_cut), GDK_KEY_x, GDK_CONTROL_MASK);
    add_menu_item(edit_menu, "복사", G_CALLBACK(on_copy), GDK_KEY_c, GDK_CONTROL_MASK);
    add_menu_item(edit_menu, "붙여넣기", G_CALLBACK(on_paste), GDK_KEY_v, GDK_CONTROL_MASK);
    add_menu_item(edit_menu, "모두 선택", G_CALLBACK(on_select_all), GDK_KEY_a,
                  GDK_CONTROL_MASK);
    gtk_menu_shell_append(GTK_MENU_SHELL(edit_menu), gtk_separator_menu_item_new());
    add_menu_item(edit_menu, "찾기", G_CALLBACK(on_find), GDK_KEY_f, GDK_CONTROL_MASK);
    add_menu_item(edit_menu, "바꾸기", G_CALLBACK(on_replace), GDK_KEY_h, GDK_CONTROL_MASK);

    GtkWidget *view_menu = make_menu(menu_bar, "보기");
    GtkWidget *wrap_item = gtk_check_menu_item_new_with_label("줄 바꿈");
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(wrap_item), FALSE);
    g_signal_connect(wrap_item, "toggled", G_CALLBACK(on_wrap_toggled), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(view_menu), wrap_item);

    GtkWidget *help_menu = make_menu(menu_bar, "도움말");
    add_menu_item(help_menu, "정보", G_CALLBACK(on_about), 0, 0);

    GtkWidget *toolbar = gtk_toolbar_new();
    gtk_toolbar_set_style(GTK_TOOLBAR(toolbar), GTK_TOOLBAR_BOTH_HORIZ);
    gtk_box_pack_start(GTK_BOX(box), toolbar, FALSE, FALSE, 0);

    add_tool_button(toolbar, "document-new", "새로 만들기", G_CALLBACK(on_new));
    add_tool_button(toolbar, "document-open", "열기", G_CALLBACK(on_open));
    add_tool_button(toolbar, "document-save", "저장", G_CALLBACK(on_save));
    GtkToolItem *separator = gtk_separator_tool_item_new();
    gtk_toolbar_insert(GTK_TOOLBAR(toolbar), separator, -1);
    add_tool_button(toolbar, "help-about", "정보", G_CALLBACK(on_about));

    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_box_pack_start(GTK_BOX(box), scrolled, TRUE, TRUE, 0);

    app.view = gtk_text_view_new();
    app.buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app.view));
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(app.view), GTK_WRAP_NONE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(app.view), 8);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(app.view), 8);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(app.view), 6);
    gtk_container_add(GTK_CONTAINER(scrolled), app.view);

    g_signal_connect(app.buffer, "changed", G_CALLBACK(on_buffer_changed), NULL);
    g_signal_connect(app.buffer, "modified-changed",
                     G_CALLBACK(on_modified_changed), NULL);
    g_signal_connect(app.buffer, "mark-set", G_CALLBACK(on_mark_set), NULL);

    gtk_box_pack_start(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL),
                       FALSE, FALSE, 0);

    GtkWidget *status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    app.status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app.status), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(app.status), "status");
    gtk_widget_set_margin_start(app.status, 8);
    gtk_widget_set_margin_end(app.status, 8);
    gtk_widget_set_margin_top(app.status, 4);
    gtk_widget_set_margin_bottom(app.status, 4);
    gtk_box_pack_start(GTK_BOX(status_box), app.status, TRUE, TRUE, 0);

    GtkWidget *toolkit_label = gtk_label_new("GTK+ 3");
    gtk_style_context_add_class(gtk_widget_get_style_context(toolkit_label), "status");
    gtk_widget_set_margin_end(toolkit_label, 8);
    gtk_box_pack_end(GTK_BOX(status_box), toolkit_label, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(box), status_box, FALSE, FALSE, 0);

    gtk_text_buffer_set_text(app.buffer,
                             "GTK 편집기에 오신 것을 환영합니다.\n"
                             "파일 메뉴에서 열기/저장을 사용해 보세요.\n",
                             -1);
    gtk_text_buffer_set_modified(app.buffer, FALSE);

    if (argc > 1) {
        load_file(argv[1]);
    }

    update_title();
    update_status();
    gtk_widget_show_all(app.window);
    gtk_main();

    g_free(app.filename);
    g_object_unref(app.accel_group);
    return 0;
}
