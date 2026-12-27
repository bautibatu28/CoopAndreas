#include "stdafx.h"
#include "CNetworkAnimQueue.h"
#include <COpCodeSync.h>
#include <CTaskSequenceSync.h>

static constexpr uint32_t MAX_WAIT_MS = 5000;

void CNetworkAnimQueue::AddOpCode(const uint8_t* buffer, int bufferSize)
{
	//CChat::AddMessage("AddOpCode %x %d", buffer, bufferSize);

	// the animation can't be loaded, don't try it in every frame until the end of the world
	uint32_t now = std::max<uint32_t>(GetTickCount(), 1);
	uint32_t queuedAt = ms_nProcessedQueuedAt != 0 ? ms_nProcessedQueuedAt : now;
	if (now - queuedAt > MAX_WAIT_MS)
		return;

	if (buffer && bufferSize > 0)
		ms_vQueue.push_back({std::vector<uint8_t>(buffer, buffer + bufferSize), queuedAt});
}

void CNetworkAnimQueue::Process()
{
	// What isn't ready yet is added to the same queue again while it is being processed. The loop went over a list which had been
	// moved to another place of the memory, and then all the ones which had to wait were deleted
	std::vector<SQueuedOpCode> opCodes;
	opCodes.swap(ms_vQueue);
	for (const SQueuedOpCode& opCode : opCodes)
	{
		ms_nProcessedQueuedAt = opCode.queuedAt;
		COpCodeSync::HandlePacket(opCode.data.data(), static_cast<int>(opCode.data.size()));
	}
	ms_nProcessedQueuedAt = 0;

	std::vector<CTaskSequenceSync::SQueuedSequence> sequences;
	sequences.swap(CTaskSequenceSync::ms_vTaskSequences);
	for (CTaskSequenceSync::SQueuedSequence& sequence : sequences)
	{
		if (GetTickCount() - sequence.queuedAt > MAX_WAIT_MS)
			continue;

		CTaskSequenceSync::ms_nProcessedQueuedAt = sequence.queuedAt;
		CTaskSequenceSync::HandlePacket(sequence.data.data(), static_cast<int>(sequence.data.size()));
	}
	CTaskSequenceSync::ms_nProcessedQueuedAt = 0;
}
