# mod-gear-set

Módulo para AzerothCore que permite **guardar sets de equipamiento** con nombre y recuperarlos rápidamente al inventario.

## Características

- **Guardar set**: captura todos los items equipados en ese momento y los guarda en la base de datos con un nombre personalizado.
- **Listar sets**: muestra todos los sets disponibles con ID, nombre, número de objetos y creador.
- **Inspeccionar set**: detalla cada slot y el nombre del item correspondiente.
- **Obtener set**: añade todos los items del set directamente al inventario del personaje.
- **Eliminar set**: borra un set de la base de datos (requiere GM).
- **Recarga en caliente**: recarga los sets desde BD sin reiniciar el servidor.

## Instalación

1. Copiar la carpeta `mod-gear-set` al directorio `modules/`.
2. Ejecutar `sql/mod_gear_set.sql` en la base de datos **world** (`acore_world`).
3. Recompilar el servidor (`make -j$(nproc) && make install`).
4. Copiar `conf/mod_gear_set.conf.dist` a la carpeta `conf/` del servidor y renombrarlo a `mod_gear_set.conf`.
5. Reiniciar el servidor.

## Comandos

Todos los comandos requieren al menos nivel de seguridad **Moderador** (`SEC_MODERATOR`), excepto `.gearset delete` (GameMaster) y `.gearset reload` (Administrador).

| Comando | Descripción |
|---|---|
| `.gearset save <nombre> [descripcion]` | Guarda el equipamiento actual como un set |
| `.gearset list` | Lista todos los sets disponibles con su ID |
| `.gearset info <id>` | Muestra cada slot e item del set |
| `.gearset get <id>` | Añade todos los items del set al inventario |
| `.gearset delete <id>` | Elimina un set (requiere GM) |
| `.gearset reload` | Recarga sets desde la BD sin reiniciar (requiere Admin) |

## Ejemplo de uso

```
# Equipar el gear que quieres guardar y luego:
.gearset save T10Warrior Tier 10 de guerrero tanque

# Ver sets disponibles:
.gearset list
  [1] T10Warrior -- 16 obj(s) -- Tier 10 de guerrero tanque -- creado por Thormir

# Ver detalle de un set:
.gearset info 1
  [GearSet] Set #1: T10Warrior  (creado por Thormir)
    [Slot  0] Cabeza             -- [Boneguard Commander's Pauldrons] entry: 50966
    [Slot  4] Pecho              -- [Boneguard Commander's Breastplate] entry: 50963
    ...

# Dar el set al inventario:
.gearset get 1
  Set 'T10Warrior' añadido al inventario (16 objeto(s)).

# Eliminar un set:
.gearset delete 1
  Set 'T10Warrior' (ID 1) eliminado correctamente.
```

## Configuración

| Clave | Predeterminado | Descripción |
|---|---|---|
| `GearSet.Enable` | `1` | Activa/desactiva el módulo |

