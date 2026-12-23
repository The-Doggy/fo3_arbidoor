#pragma once
#include <cstdint>
// types from FOSE src, because visual studio cross compile is hell

struct FOSEInterface {
  uint32_t foseVersion;
  uint32_t runtimeVersion;
  uint32_t editorVersion;
  uint32_t isEditor;
  bool (*RegisterCommand)(struct CommandInfo *info); // copies it
  // opcodes identify the plugin in saves too
  void (*SetOpcodeBase)(uint32_t opcode);
  void *(*QueryInterface)(uint32_t id);
  // call during your Query or Load functions to get a PluginHandle uniquely identifying your plugin
  // invalid if called at any other time, so call it once and save the result
  uint32_t (*GetPluginHandle)(void);
  // more unused data after this
};

struct ParamInfo {
  const char *type_name;
  uint32_t type; // 0 is text
  uint32_t optional;
};

// a console / script command
struct CommandInfo {
  const char *name, *short_name;
  uint32_t opcode; // FOSE fills this in
  const char *help;
  uint16_t needs_ref, param_count;
  ParamInfo *params;
  void *execute, *parse, *eval; // no parse is the default one
  uint32_t flags;
};

struct PluginInfo {
  enum { kInfoVersion = 1 };

  uint32_t   infoVersion;
  const char *name;
  uint32_t   version;
};

enum { kInterface_Serialization = 1 };

// lets plugins keep data next to a save (<save>.fose)
struct FOSESerializationInterface {
  typedef void (*EventCallback)(void *reserved);

  uint32_t version;
  void (*SetSaveCallback)(uint32_t plugin, EventCallback callback);
  void (*SetLoadCallback)(uint32_t plugin, EventCallback callback);
  void (*SetNewGameCallback)(uint32_t plugin, EventCallback callback);

  bool (*WriteRecord)(uint32_t type, uint32_t version, const void *buf, uint32_t length);
  bool (*OpenRecord)(uint32_t type, uint32_t version);
  bool (*WriteRecordData)(const void *buf, uint32_t length);

  bool (*GetNextRecordInfo)(uint32_t *type, uint32_t *version, uint32_t *length);
  uint32_t (*ReadRecordData)(void *buf, uint32_t length);
  // more unused data after this
};
