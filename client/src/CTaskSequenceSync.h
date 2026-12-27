#pragma once
class CTaskSequenceSync
{
public:
	static inline bool ms_bFailedToProcessSequence = false;
	struct SQueuedSequence
	{
		std::vector<uint8_t> data;
		uint32_t queuedAt;
	};
	static inline std::vector<SQueuedSequence> ms_vTaskSequences;
	static inline uint32_t ms_nProcessedQueuedAt = 0;  // of the one which is being processed, 0 - none
	static bool OnOpCodeExecuted(eScriptCommands opcode);
	static void HandlePacket(void* data, int size);
	static bool IsNeededToCollectParametes(eScriptCommands opcode);
	static bool IsOpCodeTaskSynced(eScriptCommands opcode);
};

