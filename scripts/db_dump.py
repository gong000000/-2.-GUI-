import sqlite3
import sys

db = sqlite3.connect(sys.argv[1])
print("rooms:", list(db.execute("select id,name,is_system from rooms")))
print("messages:")
for row in db.execute("select id,room_id,sender_id,kind,content from messages order by id"):
    print(row)
print("members:", list(db.execute("select room_id,user_id,last_read_id from room_members")))
