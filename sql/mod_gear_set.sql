-- ============================================================
-- mod-gear-set: Gestión de sets de equipamiento guardados
-- Base de datos: world (WorldDatabase)
-- ============================================================

DROP TABLE IF EXISTS `mod_gear_set_items`;
DROP TABLE IF EXISTS `mod_gear_sets`;

-- Cabecera de cada set
CREATE TABLE `mod_gear_sets` (
    `id`           INT UNSIGNED    NOT NULL AUTO_INCREMENT,
    `name`         VARCHAR(64)     NOT NULL COMMENT 'Nombre del set',
    `creator_name` VARCHAR(64)     NOT NULL COMMENT 'Personaje que lo creó',
    `description`  VARCHAR(255)    DEFAULT NULL COMMENT 'Descripción opcional',
    `created_at`   TIMESTAMP       NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (`id`),
    UNIQUE KEY `uq_name` (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='Sets de equipamiento guardados';

-- Items de cada set (uno por slot de equipo)
CREATE TABLE `mod_gear_set_items` (
    `set_id`       INT UNSIGNED    NOT NULL,
    `slot`         TINYINT UNSIGNED NOT NULL COMMENT 'Slot de equipo (0-18)',
    `item_entry`   INT UNSIGNED    NOT NULL COMMENT 'Entry del item',
    PRIMARY KEY (`set_id`, `slot`),
    CONSTRAINT `fk_gsi_set` FOREIGN KEY (`set_id`)
        REFERENCES `mod_gear_sets`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='Items por slot de cada set';

