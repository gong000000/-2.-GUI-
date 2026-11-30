/*
 * RetroTalk - DB 단위 테스트
 */
#include "db.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    rt_db_t db;
    char err[256] = {0};
    assert(rt_db_open(&db, ":memory:", err, sizeof(err)) == 0);

    rt_user_t alice, bob;
    assert(rt_db_register(&db, "alice", "password123", "Alice",
                          &alice, err, sizeof(err)) == 0);
    assert(rt_db_register(&db, "bob", "password123", "Bob",
                          &bob, err, sizeof(err)) == 0);
    assert(rt_db_register(&db, "alice", "password123", "Alice2",
                          &alice, err, sizeof(err)) != 0);

    rt_user_t login;
    assert(rt_db_login(&db, "alice", "wrong", &login,
                       err, sizeof(err)) != 0);
    assert(rt_db_login(&db, "alice", "password123", &login,
                       err, sizeof(err)) == 0);
    assert(login.id == alice.id);
    assert(strcmp(login.nickname, "Alice") == 0);

    rt_user_t *users = NULL;
    int user_count = 0;
    assert(rt_db_list_users(&db, &users, &user_count) == 0);
    assert(user_count == 3); /* bot + alice + bob */
    rt_db_free_users(users);

    int retro_id = 0, secret_id = 0;
    assert(rt_db_create_room(&db, "retro", "90s", alice.id, 0, "",
                             &retro_id, err, sizeof(err)) == 0);
    assert(rt_db_create_room(&db, "retro", "dup", alice.id, 0, "",
                             &retro_id, err, sizeof(err)) != 0);
    assert(rt_db_create_room(&db, "secret", "private", alice.id, 1, "pass1234",
                             &secret_id, err, sizeof(err)) == 0);

    rt_room_t *rooms = NULL;
    int room_count = 0;
    assert(rt_db_list_rooms(&db, alice.id, &rooms, &room_count) == 0);
    assert(room_count == 3); /* lobby + retro + secret */
    int lobby_id = 0;
    for (int i = 0; i < room_count; ++i) {
        if (strcmp(rooms[i].name, "lobby") == 0) lobby_id = rooms[i].id;
    }
    assert(lobby_id > 0);
    rt_db_free_rooms(rooms);

    assert(rt_db_join_room(&db, retro_id, bob.id, "", err, sizeof(err)) == 0);
    assert(rt_db_is_member(&db, retro_id, bob.id) == 1);
    assert(rt_db_join_room(&db, secret_id, bob.id, "", err, sizeof(err)) != 0);
    assert(rt_db_join_room(&db, secret_id, bob.id, "wrong", err, sizeof(err)) != 0);
    assert(rt_db_join_room(&db, secret_id, bob.id, "pass1234", err, sizeof(err)) == 0);

    long long msg_id = 0;
    assert(rt_db_insert_message(&db, lobby_id, alice.id, RT_KIND_CHAT,
                                "hello retro", 0, &msg_id) == 0);
    assert(msg_id > 0);
    rt_message_t *msgs = NULL;
    int msg_count = 0;
    assert(rt_db_history(&db, lobby_id, 0, 50, &msgs, &msg_count) == 0);
    assert(msg_count >= 1);
    assert(strcmp(msgs[msg_count - 1].text, "hello retro") == 0);
    rt_db_free_messages(msgs);

    assert(rt_db_unread_count(&db, lobby_id, bob.id) >= 1);
    assert(rt_db_mark_read(&db, lobby_id, bob.id, msg_id) == 0);
    assert(rt_db_unread_count(&db, lobby_id, bob.id) == 0);

    int file_id = 0;
    assert(rt_db_add_file(&db, retro_id, alice.id, "demo.bin", 123,
                          "0123456789abcdef0123456789abcdef"
                          "0123456789abcdef0123456789abcdef",
                          "/tmp/demo.bin", &file_id) == 0);
    assert(file_id > 0);
    rt_file_t *files = NULL;
    int file_count = 0;
    assert(rt_db_list_files(&db, retro_id, &files, &file_count) == 0);
    assert(file_count == 1);
    assert(strcmp(files[0].name, "demo.bin") == 0);
    rt_db_free_files(files);

    rt_file_t file;
    assert(rt_db_get_file(&db, file_id, &file) == 0);
    assert(file.size == 123);

    assert(rt_db_set_ban(&db, bob.id, 1) == 0);
    assert(rt_db_login(&db, "bob", "password123", &login,
                       err, sizeof(err)) != 0);
    assert(rt_db_set_ban(&db, bob.id, 0) == 0);
    assert(rt_db_login(&db, "bob", "password123", &login,
                       err, sizeof(err)) == 0);

    assert(rt_db_count_users(&db) == 3);
    assert(rt_db_count_rooms(&db) == 3);

    rt_db_close(&db);
    printf("test_db: PASS\n");
    return 0;
}
