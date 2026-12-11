# NexusBeliefs evidence contracts

Baseline `AI-13` at `238dd28`. See the [implementation plan](NexusBeliefs-Implementation-Plan.md) and [truth leak guards](Reference/03-memory-beliefs/truth-leak-guards.md).

| Data | Authority and lifetime |
|---|---|
| Audience | The observer's opaque Vision audience or the host's route for the Attention listener generation. Segregate tracks and pending cues by audience. |
| Vision position | A transmitted, positive-weight body point from a successfully applied ray request. Take its endpoint, sample clock and sequence from the request held until completion. Select the newest fresh point, then the largest weighted transmission, then the lowest point index. Failed, blocked, superseded or expired results authorize no position. |
| Vision quality | Use the published detection stage. Glimpse and Noticed give weak estimates. Fresh Identified or Recognized visual evidence may establish visibility. Use an explicit authorized recognition token for individual identity. Current Vision recognition supplies stage only. Position estimates omit identity, actor handles, and raw optical data. |
| Hearing wedge | Localize at reception from the retained listener origin and perceived propagation endpoint for the sample. In the outdoor propagation path the latter comes from the sampled event. Diffuse or unavailable directions yield no position. Use an acoustic outlet for localization when indirect-path data becomes available. The retained wedge carries coarse direction and angular uncertainty, a range interval, confidence and sample and arrival times. |
| Attention delivery | Keep the wedge by value in bounded host storage under listener generation, cue modality, cue ordinal and arrival time. Hold through matching cognitive release. Check release clock and discard expired, unmatched, cancelled or rebound samples. Consume only after successful belief delivery. |

The old Vision observation fields, Hearing propagation and reception rows, and Attention release fields remain unchanged. Vision output views expire after the next consumed frame, successful prepare, or shutdown. Copy estimates needed across that boundary. The bridge consumes positions from final frame observations. Earlier transitions can precede pair removal or a detection change in the same frame and must be revalidated against final observations before positional use. A repeated observation may echo the same ray sequence. The bridge should suppress repetitions and allow a fresh stage upgrade without repeatedly applying the same location estimate. An opaque Vision observation ID routes sensor-local continuity only. It never names a world entity.

Use monotonic simulation time in microseconds and positions in metres. Convert engine coordinates at the adapter. Compute portable update order by sample time and then a stable producer, audience and sequence key. Keep actual delivery time distinct from acquisition and arrival. Reject future, expired and out-of-window evidence. Keep dedup records until the sample ages out, with explicit capacity handling and no insertion when admission fails. A late observation may support a current estimate without rewinding lifecycle clocks or restoring stale visibility. Same admitted rows and clock steps must replay deterministically.

In the delayed-sound fixture, moving a listener after reception leaves the retained wedge fixed at its sample origin. On release the track receives an uncertain direction and range interval with no source identity. In the foliage fixture, an old sighting continues to age while opaque foliage supplies no usable position or exclusion. Confirmed region coverage has its own sample key and independent provider contract.

Portable Beliefs accepts value evidence and bounded physical navigation and coverage queries. Only the host bridge imports producer types. It uses no hidden actor location or identity to repair missing evidence.

## Unreal frame integration

Own one `FNexusBeliefsHost` per authorized audience on the game thread. Bind it to one Attention listener ID, its generation, and the Vision producer epoch. Increase both generation and epoch on rebind. A different listener needs its own host. Provide the sampled listener and the physical propagation endpoint from the successful heard cue to `CaptureHeardSound` before consuming that cue's cognitive release. The bridge converts centimetres to metres, localizes once, and retains only the sanitized wedge and cue route. Do not query actor transforms to reconstruct an old sample.

Feed final Vision observations and completed Attention cognition through `Update` during the perception update phase. Supply the actual Vision producer epoch for a nonempty observation span. The frame inputs remain borrowed for the call. Stable pending data survives the call by value, including matched releases if belief publication fails. Deferred rows remain bounded and expire by sample age. A successful rebind discards pending data and invalidates prior read views and handles. Use a new host instance when a world starts a new simulation clock.

Consumers read the host's const runtime view during the following decision phase. Copy tracks and transitions needed across a successful update or rebind. Keep the upstream producer and its ray port alive until cancellation drains under their existing ownership contract.
