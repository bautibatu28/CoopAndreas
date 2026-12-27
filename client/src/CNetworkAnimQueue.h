#pragma once
class CNetworkAnimQueue
{
private:
	struct SQueuedOpCode
	{
		std::vector<uint8_t> data;
		uint32_t queuedAt;
	};
	static inline std::vector<SQueuedOpCode> ms_vQueue;
	static inline uint32_t ms_nProcessedQueuedAt = 0;  // of the one which is being processed, 0 - none

public:
	static void AddOpCode(const uint8_t* buffer, int bufferSize);
	static void Process();
};

