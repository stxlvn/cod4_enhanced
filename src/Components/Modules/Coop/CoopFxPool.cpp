#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopFxPool.hpp"

// 2026-12-11. The effects system has room for 2048 pieces (sprites, flashes, bits of debris) in the whole level; when all are in use
// new ones are left out ("FX_ELEM_LIMIT exceeded"): The Bog, for seconds at a time, with two players shooting. The pieces move to
// an array of our own with 4096 places. A piece's handle is its offset in the array / 4 in 16 bits (read as unsigned everywhere),
// so 6553 would be the most.
// Saves keep the game's own form, with 2048 places: what a save gets is a copy in which the pieces are packed into those (a save from
// before this change loads, and so does a new one without it). Should there be more than 2048 of them at that moment, the copy does
// without the rest; the running game keeps them.

namespace Components
{
	namespace
	{
		struct Elem // FxElem
		{
			union
			{
				int nextFree;
				std::uint8_t defIndex;
			};
			std::uint16_t next, prev; // handles, in the list of its effect
			std::uint8_t rest[0x20];
		};
		static_assert(sizeof(Elem) == 0x28);

		constexpr int PIECES = 4096, OLD_PIECES = 2048;
		constexpr std::uint16_t NONE = 0xFFFF;
		constexpr DWORD SYSTEM = 0xC21580, SYSTEM_SIZE = 0xA60;    // FxSystem
		constexpr DWORD BUFFERS = 0xC22000, BUFFERS_SIZE = 0x47480; // FxSystemBuffers: effects, then the pieces
		constexpr DWORD OLD_ELEMS = 0xC42000;
		constexpr int EFFECTS = 1024, EFFECT_SIZE = 0x80;

		Elem elems[PIECES];
		std::uint8_t systemCopy[SYSTEM_SIZE];
		std::uint8_t buffersCopy[BUFFERS_SIZE];
		bool topFirst = false; // QA (coop_qa_fxtop 1): the new places go first, so that every save has to pack them
		int room = OLD_PIECES; // of a save; QA (coop_qa_fxtop 2): less

		template <typename T> T& At(std::uint8_t* base, DWORD offset)
		{
			return *reinterpret_cast<T*>(base + offset);
		}

		std::uint16_t Handle(int index)
		{
			return static_cast<std::uint16_t>(index * sizeof(Elem) / 4);
		}

		int Index(std::uint16_t handle)
		{
			return handle / static_cast<int>(sizeof(Elem) / 4);
		}

		bool Valid(std::uint16_t handle)
		{
			return handle % (sizeof(Elem) / 4) == 0 && Index(handle) < PIECES;
		}

		void Qa()
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				return;
			const auto* d = Dvars::Functions::Dvar_FindVar("coop_qa_fxtop");
			const char c = d && d->current.string ? d->current.string[0] : '0';
			topFirst = c == '1' || c == '2';
			room = c == '2' ? 200 : OLD_PIECES;
		}

		// The free places: the chain of the game's own ones (first: system + 0x184) goes on into ours.
		void FreeOwn()
		{
			int& first = *reinterpret_cast<int*>(SYSTEM + 0x184); // FxSystem::firstFreeElem
			Qa();
			for (int i = OLD_PIECES; i < PIECES; ++i)
				elems[i].nextFree = i + 1 < PIECES ? i + 1 : -1;
			if (topFirst)
			{
				elems[PIECES - 1].nextFree = first;
				first = OLD_PIECES;
				return;
			}
			int* end = &first;
			for (int n = 0; *end >= 0 && *end < OLD_PIECES && n <= OLD_PIECES; ++n)
				end = &elems[*end].nextFree;
			*end = OLD_PIECES;
		}

		// FX_InitSystem's call of FX_ResetSystem (ecx = the system)
		void __declspec(naked) ResetSystem_Stub()
		{
			__asm
			{
				mov eax, 0x4712B0
				call eax
				pushad
				call FreeOwn
				popad
				retn
			}
		}

		// FX_Restore: the buffers from the save (its pieces in the game's own array), before anything uses them
		void __cdecl ReadBuffers(void* file, int size, void* to)
		{
			Utils::Hook::Call<void(void*, int, void*)>(0x58E7B0)(file, size, to);
			std::memcpy(elems, reinterpret_cast<const void*>(OLD_ELEMS), OLD_PIECES * sizeof(Elem));
			FreeOwn();
		}

		// A copy of the system for a save: the effects' lists in the same order, their pieces in places 0, 1, 2...
		void Pack()
		{
			std::memcpy(systemCopy, reinterpret_cast<const void*>(SYSTEM), SYSTEM_SIZE);
			std::memcpy(buffersCopy, reinterpret_cast<const void*>(BUFFERS), BUFFERS_SIZE);
			auto* to = reinterpret_cast<Elem*>(buffersCopy + (OLD_ELEMS - BUFFERS));
			std::memset(to, 0, OLD_PIECES * sizeof(Elem));
			At<void*>(systemCopy, 0x170) = buffersCopy; // effects, elems: for what is saved of their physics after this
			At<void*>(systemCopy, 0x174) = to;
			const int active = At<int>(systemCopy, 0x194); // activeElemCount
			int used = 0, left = 0, broken = 0;

			if (At<int>(systemCopy, 0x9C0) > 0) // activeSpotLightElemCount: the one piece outside of the lists
			{
				std::uint16_t& handle = At<std::uint16_t>(systemCopy, 0x9C6);
				if (Valid(handle))
				{
					to[used] = elems[Index(handle)];
					handle = Handle(used++);
				}
			}

			std::uint32_t at = At<std::uint32_t>(systemCopy, 0x1B0);         // firstActiveEffect
			const std::uint32_t end = At<std::uint32_t>(systemCopy, 0x1B8);  // firstFreeEffect
			for (int n = 0; at != end && n < EFFECTS; ++at, ++n)
			{
				const DWORD effectAt = At<std::uint16_t>(systemCopy, 0x1BC + (at & (EFFECTS - 1)) * 2) * 4u;
				if (effectAt >= EFFECTS * EFFECT_SIZE)
					continue;
				std::uint8_t* effect = buffersCopy + effectAt;
				if ((At<std::uint32_t>(effect, 4) & 0xFFFF) == 0) // (let go of: its pieces are gone)
					continue;
				std::uint16_t& sorted = At<std::uint16_t>(effect, 0xE);
				std::uint16_t newSorted = NONE;
				bool any = false;
				for (int list = 0; list < 3; ++list)
				{
					std::uint16_t* link = &At<std::uint16_t>(effect, 8 + list * 2);
					std::uint16_t from = *link, prev = NONE;
					bool sortedPart = false; // (the list of sprites: from this piece on they are sorted)
					for (int k = 0; from != NONE; ++k)
					{
						if (!Valid(from) || k >= PIECES)
						{
							++broken;
							break;
						}
						const Elem& elem = elems[Index(from)];
						if (list == 0 && from == sorted)
							sortedPart = true;
						// no room: an effect is left with one piece at least, so that its count of them stays above 0
						if (used == OLD_PIECES || (any && active - left > room))
						{
							++left;
							--At<std::uint32_t>(effect, 4); // status: the effect's reference count in the low half
						}
						else
						{
							const std::uint16_t handle = Handle(used);
							to[used] = elem;
							to[used].prev = prev;
							*link = handle;
							link = &to[used].next;
							prev = handle;
							if (sortedPart && newSorted == NONE)
								newSorted = handle;
							any = true;
							++used;
						}
						from = elem.next;
					}
					*link = NONE;
				}
				sorted = newSorted;
			}

			for (int i = used; i < OLD_PIECES; ++i)
				to[i].nextFree = i + 1 < OLD_PIECES ? i + 1 : -1;
			At<int>(systemCopy, 0x184) = used < OLD_PIECES ? used : -1;
			At<int>(systemCopy, 0x194) = used;
			if (topFirst || left || broken || used + left != active)
				Coop::Log("effects: a save with %d of %d pieces (%d left out, %d lists broken)", used, active, left, broken);
		}

		// FX_Save: the system, then its buffers
		void __cdecl WriteSystem(void* file, int size, const void*)
		{
			Pack();
			Utils::Hook::Call<void(void*, int, const void*)>(0x58E4C0)(file, size, systemCopy);
		}

		void __cdecl WriteBuffers(void* file, int size, const void*)
		{
			Utils::Hook::Call<void(void*, int, const void*)>(0x58E4C0)(file, size, buffersCopy);
		}
	}

	void CoopFxPool::Install()
	{
		// FxSystem::elems: FX_InitSystem, FX_Restore
		Utils::Hook::Set<DWORD>(0x4713FD, reinterpret_cast<DWORD>(elems));
		Utils::Hook::Set<DWORD>(0x462AD2, reinterpret_cast<DWORD>(elems));
		Utils::Hook(0x47143D, ResetSystem_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x462B08, ReadBuffers, HOOK_CALL).install()->quick();
		Utils::Hook(0x462B9C, WriteSystem, HOOK_CALL).install()->quick();
		Utils::Hook(0x462BAF, WriteBuffers, HOOK_CALL).install()->quick();
		Utils::Hook::Set<DWORD>(0x462BD1, reinterpret_cast<DWORD>(systemCopy)); // FX_SavePhysicsData's system
	}
}
