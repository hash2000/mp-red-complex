-- Цвет участника в чате: номер в палитре темы, закреплённый за участником
-- на этом узле (= на сервере, к которому подключаются). Номер, а не сам
-- цвет: тему можно сменить, а участник сохранит своё место в палитре.
CREATE TABLE IF NOT EXISTS "collab_participant_colors" (
	"subject" TEXT PRIMARY KEY,
	"color" INTEGER NOT NULL DEFAULT 0,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);
