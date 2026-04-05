#include "ScriptMgr.h"
#include "Player.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "ChatCommand.h"
#include "StringFormat.h"
#include <unordered_map>
#include <vector>
#include <mutex>
#include <algorithm>

// ─── Estructuras de datos ─────────────────────────────────────────────────────

struct GearSetItem
{
    uint8  slot;
    uint32 itemEntry;
};

struct GearSetInfo
{
    uint32                   id;
    std::string              name;
    std::string              creatorName;
    std::string              description;
    std::vector<GearSetItem> items;
};

// ─── Manager ─────────────────────────────────────────────────────────────────

class GearSetMgr
{
public:
    static GearSetMgr* instance()
    {
        static GearSetMgr inst;
        return &inst;
    }

    // ── Configuración ──────────────────────────────────────────────────────────
    static bool IsEnabled()
    {
        return sConfigMgr->GetOption<bool>("GearSet.Enable", true);
    }

    // ── Carga todos los sets desde la BD ──────────────────────────────────────
    void LoadAllSets()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _sets.clear();

        // 1) Cargar cabeceras
        QueryResult result = WorldDatabase.Query(
            "SELECT id, name, creator_name, COALESCE(description,'') "
            "FROM mod_gear_sets ORDER BY id");

        if (!result)
            return;

        do
        {
            Field* fields = result->Fetch();
            GearSetInfo info;
            info.id          = fields[0].Get<uint32>();
            info.name        = fields[1].Get<std::string>();
            info.creatorName = fields[2].Get<std::string>();
            info.description = fields[3].Get<std::string>();
            _sets[info.id]   = std::move(info);
        }
        while (result->NextRow());

        // 2) Cargar items de cada set
        QueryResult itemResult = WorldDatabase.Query(
            "SELECT set_id, slot, item_entry "
            "FROM mod_gear_set_items ORDER BY set_id, slot");

        if (itemResult)
        {
            do
            {
                Field* fields  = itemResult->Fetch();
                uint32 setId   = fields[0].Get<uint32>();
                uint8  slot    = fields[1].Get<uint8>();
                uint32 entry   = fields[2].Get<uint32>();

                auto it = _sets.find(setId);
                if (it != _sets.end())
                    it->second.items.push_back({ slot, entry });
            }
            while (itemResult->NextRow());
        }

        LOG_INFO("module", "GearSet: {} set(s) cargados desde la base de datos.",
            _sets.size());
    }

    // ── Obtener set por ID (nullptr si no existe) ─────────────────────────────
    GearSetInfo const* GetSet(uint32 id) const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        auto it = _sets.find(id);
        return (it != _sets.end()) ? &it->second : nullptr;
    }

    // ── Comprobar si existe un set con ese nombre (sin escapar) ───────────────
    bool NameExists(std::string const& rawName) const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        for (auto const& pair : _sets)
            if (pair.second.name == rawName)
                return true;
        return false;
    }

    // ── Obtener todos los sets ordenados por ID ───────────────────────────────
    std::vector<GearSetInfo const*> GetAllSets() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        std::vector<GearSetInfo const*> result;
        result.reserve(_sets.size());
        for (auto const& pair : _sets)
            result.push_back(&pair.second);
        std::sort(result.begin(), result.end(),
            [](GearSetInfo const* a, GearSetInfo const* b)
            { return a->id < b->id; });
        return result;
    }

    // ── Guardar nuevo set en BD y caché ───────────────────────────────────────
    // rawName/rawCreator/rawDesc son los valores sin escapar.
    // Devuelve el ID asignado, 0 en caso de error.
    uint32 SaveSet(std::string const& rawName,
                   std::string const& rawCreator,
                   std::string const& rawDesc,
                   std::vector<GearSetItem> const& items)
    {
        // Escapar para uso seguro en SQL
        std::string eName = rawName;
        std::string eCreator = rawCreator;
        std::string eDesc = rawDesc;
        WorldDatabase.EscapeString(eName);
        WorldDatabase.EscapeString(eCreator);
        WorldDatabase.EscapeString(eDesc);

        // Insertar cabecera
        WorldDatabase.DirectExecute(Acore::StringFormat(
            "INSERT INTO mod_gear_sets (name, creator_name, description) "
            "VALUES ('{}', '{}', '{}')",
            eName, eCreator, eDesc));

        // Obtener el ID recién insertado buscando por nombre
        QueryResult idRes = WorldDatabase.Query(
            "SELECT id FROM mod_gear_sets WHERE name = '{}'", eName);
        if (!idRes)
            return 0;

        uint32 newId = idRes->Fetch()[0].Get<uint32>();

        // Insertar items
        for (auto const& gsi : items)
        {
            WorldDatabase.DirectExecute(Acore::StringFormat(
                "INSERT INTO mod_gear_set_items (set_id, slot, item_entry) "
                "VALUES ({}, {}, {})",
                newId, static_cast<uint32>(gsi.slot), gsi.itemEntry));
        }

        // Actualizar caché con los valores originales (sin escapar)
        {
            std::lock_guard<std::mutex> lock(_mutex);
            GearSetInfo info;
            info.id          = newId;
            info.name        = rawName;
            info.creatorName = rawCreator;
            info.description = rawDesc;
            info.items       = items;
            _sets[newId]     = std::move(info);
        }

        return newId;
    }

    // ── Eliminar set de BD y caché ────────────────────────────────────────────
    bool DeleteSet(uint32 id)
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if (_sets.find(id) == _sets.end())
                return false;
        }

        // ON DELETE CASCADE borra los items automáticamente
        WorldDatabase.DirectExecute(Acore::StringFormat(
            "DELETE FROM mod_gear_sets WHERE id = {}", id));

        {
            std::lock_guard<std::mutex> lock(_mutex);
            _sets.erase(id);
        }

        return true;
    }

private:
    mutable std::mutex _mutex;
    std::unordered_map<uint32, GearSetInfo> _sets;
};

#define sGearSet GearSetMgr::instance()

// ─── Helper: nombre del slot ──────────────────────────────────────────────────

static char const* GetSlotName(uint8 slot)
{
    switch (slot)
    {
        case EQUIPMENT_SLOT_HEAD:      return "Cabeza";
        case EQUIPMENT_SLOT_NECK:      return "Cuello";
        case EQUIPMENT_SLOT_SHOULDERS: return "Hombros";
        case EQUIPMENT_SLOT_BODY:      return "Pecho (camisa)";
        case EQUIPMENT_SLOT_CHEST:     return "Pecho";
        case EQUIPMENT_SLOT_WAIST:     return "Cintura";
        case EQUIPMENT_SLOT_LEGS:      return "Piernas";
        case EQUIPMENT_SLOT_FEET:      return "Pies";
        case EQUIPMENT_SLOT_WRISTS:    return "Muñecas";
        case EQUIPMENT_SLOT_HANDS:     return "Manos";
        case EQUIPMENT_SLOT_FINGER1:   return "Anillo 1";
        case EQUIPMENT_SLOT_FINGER2:   return "Anillo 2";
        case EQUIPMENT_SLOT_TRINKET1:  return "Reliquia 1";
        case EQUIPMENT_SLOT_TRINKET2:  return "Reliquia 2";
        case EQUIPMENT_SLOT_BACK:      return "Espalda";
        case EQUIPMENT_SLOT_MAINHAND:  return "Mano principal";
        case EQUIPMENT_SLOT_OFFHAND:   return "Mano secundaria";
        case EQUIPMENT_SLOT_RANGED:    return "A distancia";
        case EQUIPMENT_SLOT_TABARD:    return "Tabardo";
        default:                       return "Desconocido";
    }
}

// ─── Script de mundo (carga inicial) ─────────────────────────────────────────

class GearSetWorldScript : public WorldScript
{
public:
    GearSetWorldScript() : WorldScript("GearSetWorldScript") {}

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        if (GearSetMgr::IsEnabled())
            sGearSet->LoadAllSets();
    }
};

// ─── CommandScript ────────────────────────────────────────────────────────────
// .gearset save <nombre> [descripcion multipalabra]
// .gearset list
// .gearset info <id>
// .gearset get <id>
// .gearset delete <id>
// .gearset reload

using namespace Acore::ChatCommands;

class GearSetCommandScript : public CommandScript
{
public:
    GearSetCommandScript() : CommandScript("GearSetCommandScript") {}

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable sub =
        {
            { "save",   HandleGearSetSave,   SEC_GAMEMASTER,    Console::No },
            { "list",   HandleGearSetList,   SEC_GAMEMASTER,    Console::No },
            { "info",   HandleGearSetInfo,   SEC_GAMEMASTER,    Console::No },
            { "get",    HandleGearSetGet,    SEC_GAMEMASTER,    Console::No },
            { "delete", HandleGearSetDelete, SEC_GAMEMASTER,    Console::No },
            { "reload", HandleGearSetReload, SEC_ADMINISTRATOR, Console::No },
        };
        static ChatCommandTable root = { { "gearset", sub } };
        return root;
    }

    // .gearset save <nombre> [descripcion multipalabra]
    // Guarda el equipamiento actual del personaje como un nuevo set.
    // El nombre es una sola palabra; la descripción puede tener espacios.
    static bool HandleGearSetSave(ChatHandler* handler,
                                  std::string const& name,
                                  Tail description)
    {
        if (!GearSetMgr::IsEnabled())
        {
            handler->SendSysMessage("|cffff4444[GearSet]|r El módulo está desactivado.");
            return true;
        }

        if (name.empty() || name.size() > 64)
        {
            handler->SendSysMessage(
                "|cffff4444[GearSet]|r El nombre debe tener entre 1 y 64 caracteres.");
            return false;
        }

        // Comprobar duplicado usando el nombre sin escapar (para comparación en caché)
        if (sGearSet->NameExists(name))
        {
            handler->PSendSysMessage(
                "|cffff4444[GearSet]|r Ya existe un set llamado '{}'. "
                "Usa un nombre diferente.", name);
            return false;
        }

        Player* player = handler->GetSession()->GetPlayer();
        std::vector<GearSetItem> items;

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (item)
                items.push_back({ slot, item->GetEntry() });
        }

        if (items.empty())
        {
            handler->SendSysMessage(
                "|cffff4444[GearSet]|r No tienes ningún objeto equipado.");
            return false;
        }

        std::string creatorName = player->GetName();
        std::string descStr(description);  // convierte Tail (string_view) a string

        uint32 newId = sGearSet->SaveSet(name, creatorName, descStr, items);

        if (newId == 0)
        {
            handler->SendSysMessage(
                "|cffff4444[GearSet]|r Error al guardar el set en la base de datos.");
            return false;
        }

        handler->PSendSysMessage(
            "|cff00ff00[GearSet]|r Set '|cffffff00{}|r' guardado con ID |cff00ccff{}|r "
            "({} objeto(s)).",
            name, newId, static_cast<uint32>(items.size()));
        return true;
    }

    // .gearset list
    // Lista todos los sets disponibles.
    static bool HandleGearSetList(ChatHandler* handler)
    {
        if (!GearSetMgr::IsEnabled())
        {
            handler->SendSysMessage("|cffff4444[GearSet]|r El módulo está desactivado.");
            return true;
        }

        auto sets = sGearSet->GetAllSets();

        if (sets.empty())
        {
            handler->SendSysMessage(
                "|cffffff00[GearSet]|r No hay sets guardados todavía. "
                "Usa |cff00ccff.gearset save <nombre>|r para crear uno.");
            return true;
        }

        handler->PSendSysMessage(
            "|cffffff00[GearSet]|r Sets disponibles ({}):", sets.size());

        for (GearSetInfo const* info : sets)
        {
            uint32 count = static_cast<uint32>(info->items.size());
            if (!info->description.empty())
                handler->PSendSysMessage(
                    "  |cff00ccff[{}]|r |cffffff00{}|r"
                    " -- {} obj(s) -- |cffaaaaaa{}|r -- por {}",
                    info->id, info->name, count,
                    info->description, info->creatorName);
            else
                handler->PSendSysMessage(
                    "  |cff00ccff[{}]|r |cffffff00{}|r"
                    " -- {} obj(s) -- por {}",
                    info->id, info->name, count, info->creatorName);
        }

        handler->SendSysMessage(
            "|cffaaaaaa Usa .gearset info <id> o .gearset get <id>|r");
        return true;
    }

    // .gearset info <id>
    // Muestra los items de un set.
    static bool HandleGearSetInfo(ChatHandler* handler, uint32 setId)
    {
        if (!GearSetMgr::IsEnabled())
        {
            handler->SendSysMessage("|cffff4444[GearSet]|r El módulo está desactivado.");
            return true;
        }

        GearSetInfo const* info = sGearSet->GetSet(setId);
        if (!info)
        {
            handler->PSendSysMessage(
                "|cffff4444[GearSet]|r Set con ID {} no encontrado.", setId);
            return false;
        }

        handler->PSendSysMessage(
            "|cffffff00[GearSet] Set #{}: {}|r  (por {})",
            info->id, info->name, info->creatorName);

        if (!info->description.empty())
            handler->PSendSysMessage(
                "  |cffaaaaaa{}|r", info->description);

        handler->PSendSysMessage("  Items ({}):", info->items.size());

        for (auto const& gsi : info->items)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(gsi.itemEntry);
            char const* itemName = proto ? proto->Name1.c_str() : "Desconocido";
            handler->PSendSysMessage(
                "    |cff00ccff[{:>2}]|r {:<20} |cffffff00{}|r  (entry: {})",
                static_cast<uint32>(gsi.slot),
                GetSlotName(gsi.slot),
                itemName,
                gsi.itemEntry);
        }

        handler->PSendSysMessage(
            "|cffaaaaaa .gearset get {} para añadir al inventario.|r", setId);
        return true;
    }

    // .gearset get <id>
    // Añade todos los items del set al inventario del personaje.
    static bool HandleGearSetGet(ChatHandler* handler, uint32 setId)
    {
        if (!GearSetMgr::IsEnabled())
        {
            handler->SendSysMessage("|cffff4444[GearSet]|r El módulo está desactivado.");
            return true;
        }

        GearSetInfo const* info = sGearSet->GetSet(setId);
        if (!info)
        {
            handler->PSendSysMessage(
                "|cffff4444[GearSet]|r Set con ID {} no encontrado.", setId);
            return false;
        }

        Player* player = handler->GetSession()->GetPlayer();

        uint32 added  = 0;
        uint32 failed = 0;

        for (auto const& gsi : info->items)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(gsi.itemEntry);
            if (!proto)
            {
                ++failed;
                LOG_WARN("module",
                    "GearSet: Set #{} – entry {} no existe en item_template.",
                    setId, gsi.itemEntry);
                continue;
            }

            ItemPosCountVec dest;
            InventoryResult msg = player->CanStoreNewItem(
                NULL_BAG, NULL_SLOT, dest, gsi.itemEntry, 1);

            if (msg != EQUIP_ERR_OK)
            {
                ++failed;
                handler->PSendSysMessage(
                    "|cffff8800[GearSet]|r No se pudo añadir '{}'"
                    " (inventario lleno o restricción {}).",
                    proto->Name1, static_cast<uint32>(msg));
                continue;
            }

            Item* newItem = player->StoreNewItem(dest, gsi.itemEntry, true);
            if (newItem)
            {
                player->SendNewItem(newItem, 1, true, false);
                ++added;
            }
            else
            {
                ++failed;
            }
        }

        if (failed == 0)
            handler->PSendSysMessage(
                "|cff00ff00[GearSet]|r Set '|cffffff00{}|r' añadido al inventario"
                " ({} objeto(s)).",
                info->name, added);
        else
            handler->PSendSysMessage(
                "|cffffff00[GearSet]|r Set '{}': {} añadido(s), {} fallido(s).",
                info->name, added, failed);

        return true;
    }

    // .gearset delete <id>
    // Elimina un set (requiere nivel GameMaster).
    static bool HandleGearSetDelete(ChatHandler* handler, uint32 setId)
    {
        if (!GearSetMgr::IsEnabled())
        {
            handler->SendSysMessage("|cffff4444[GearSet]|r El módulo está desactivado.");
            return true;
        }

        GearSetInfo const* info = sGearSet->GetSet(setId);
        if (!info)
        {
            handler->PSendSysMessage(
                "|cffff4444[GearSet]|r Set con ID {} no encontrado.", setId);
            return false;
        }

        std::string setName = info->name;

        if (!sGearSet->DeleteSet(setId))
        {
            handler->PSendSysMessage(
                "|cffff4444[GearSet]|r Error al eliminar el set {}.", setId);
            return false;
        }

        handler->PSendSysMessage(
            "|cff00ff00[GearSet]|r Set '|cffffff00{}|r' (ID {}) eliminado.",
            setName, setId);
        return true;
    }

    // .gearset reload
    // Recarga todos los sets desde la BD (útil tras edición manual en BD).
    static bool HandleGearSetReload(ChatHandler* handler)
    {
        sGearSet->LoadAllSets();
        auto sets = sGearSet->GetAllSets();
        handler->PSendSysMessage(
            "|cff00ff00[GearSet]|r Sets recargados desde la BD: {} set(s).",
            sets.size());
        return true;
    }
};

// ─── Registro ─────────────────────────────────────────────────────────────────

void AddSC_mod_gear_set()
{
    new GearSetWorldScript();
    new GearSetCommandScript();
}
