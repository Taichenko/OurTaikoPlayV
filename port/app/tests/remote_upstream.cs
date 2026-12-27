// Upstream's own RemoteClock, RemoteDelay, RemoteInputs, RemotePlayout, RemoteLink and LiveConnection, answering the
// script of remote_upstream.py as remote_timing_test --ask does. What they lean on and is no part of the question is
// stood in for here: the session (which only sends), the game's play session (which only listens) and its results.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using OurTaiko.Remote.Proto;

namespace OurTaiko
{
    public enum Crown { None, Clear, FullCombo, DonderfulCombo }
    public sealed class PlayResult
    {
        public int Score, Good, Ok, Bad, MaxCombo, Rolls, AdLibGood, AdLibOk, Mines;
        public double GaugePoints;
        public bool IsClear;
        public Crown StoredCrown;
    }
    public sealed class PlayerInfo { public string name; }
    static class Log
    {
        public static void Info(string tag, string text) { }
        public static void Warn(string tag, string text) { }
    }
    public sealed class PlaySession
    {
        public void Hit(bool ka, double at) => Remote.Program.Say(" " + Remote.Program.Bits(at));
        public void Advance(double to, bool auto) => Remote.Program.Say(" to " + Remote.Program.Bits(to));
    }
}
namespace OurTaiko.Chara { public struct DonLook { } }
namespace OurTaiko.Online
{
    public sealed class PlayRecord
    {
        public int Speed, Random;
        public bool Inverse, Display;
        public readonly List<int> Flipped = new List<int>();
        public static bool IsKa(int type) => type == 0 || type == 3;  // PlayRecord.cs
        public static bool IsRight(int type) => type >= 2;
    }
    public interface ILiveStream<TSend, TReceive> : IDisposable
    {
        Task SendAsync(TSend message);
        Task<TReceive> ReceiveAsync(CancellationToken cancel);
    }
}
namespace OurTaiko.Remote
{
    public sealed class RemoteException : Exception { public RemoteException(string code, Exception inner = null) : base(code, inner) { } }
    public enum RemoteStatus { Connected, Reconnecting, Closed }

    public sealed class RemoteSession
    {
        internal RemoteClock Clock;
        internal double Now;
        internal bool IsOnline = true;
        public RemoteStatus Status = RemoteStatus.Connected;
        internal void Send(ClientMessage message)
        {
            if (!IsOnline) return;
            if (message.Inputs is InputBatch b)
            {
                Program.Say(" batch " + b.Batch + " " + Program.Bits(b.ProgressMs) + " " + b.TimesMs.Count);
                for (int i = 0; i < b.TimesMs.Count; i++) Program.Say(" " + Program.Bits(b.TimesMs[i]) + " " + b.Types_[i]);
            }
            if (message.Finish is FinishPlay f) Program.Say(" finish " + f.LastBatch + " " + Program.Bits(f.FinalMs));
        }
    }

    /// <summary>In place of LiveConnection's Task.Delay: a tick comes when the script has one.</summary>
    static class Ticks
    {
        static TaskCompletionSource<bool> next = new TaskCompletionSource<bool>();
        static int waiting;
        public static Task Next(int ms, CancellationToken cancel)
        {
            var tick = next.Task;  // before Go may see that somebody waits, and put another in its place
            Interlocked.Increment(ref waiting);
            return tick;
        }
        public static void Reset() { next = new TaskCompletionSource<bool>(); waiting = 0; }
        public static void Wait() { while (Volatile.Read(ref waiting) == 0) Thread.Yield(); }
        /// <summary>One tick, until PingAsync waits for the next or has given the line up: it may run on in a thread of its own.</summary>
        public static void Go(Listened line)
        {
            Wait();
            var now = next;
            Reset();
            now.SetResult(true);
            while (Volatile.Read(ref waiting) == 0 && !Volatile.Read(ref line.Silent)) Thread.Yield();
        }
    }

    /// <summary>The duo's messages, telling what is asked for and when the line is given up.</summary>
    sealed class Listened : LiveMessages<ClientMessage, ServerMessage>
    {
        static readonly RemoteMessages duo = RemoteMessages.Shared;
        public bool Asked, Silent;
        public override string Tag => duo.Tag;
        public override double PingSeconds => duo.PingSeconds;
        public override int FastPings => duo.FastPings;
        public override double SilenceSeconds => duo.SilenceSeconds;
        public override bool PingsAfterFirstAnswer => duo.PingsAfterFirstAnswer;
        public override ClientMessage Ping(uint id) { Asked = true; return duo.Ping(id); }
        public override bool IsPing(ClientMessage message, out uint id) => duo.IsPing(message, out id);
        public override bool IsPong(ServerMessage message, out uint id, out double serverMs) => duo.IsPong(message, out id, out serverMs);
        public override Exception Lost(Exception inner) { Silent = true; return duo.Lost(inner); }
    }

    sealed class Stream : Online.ILiveStream<ClientMessage, ServerMessage>
    {
        readonly SemaphoreSlim any = new SemaphoreSlim(0);
        public void Push() => any.Release();
        public Task SendAsync(ClientMessage message) => Task.CompletedTask;
        public async Task<ServerMessage> ReceiveAsync(CancellationToken cancel) { await any.WaitAsync(cancel); return new ServerMessage { Notice = new Notice() }; }
        public void Dispose() { }
    }

    static class Program
    {
        static string[] words;
        static int at;
        static StreamWriter output;
        public static void Say(string text) => output.Write(text);
        public static string Bits(double v) => BitConverter.DoubleToInt64Bits(v).ToString("x16");
        static string Word() => words[at++];
        static int Whole() => int.Parse(Word(), CultureInfo.InvariantCulture);
        static double Real() => BitConverter.Int64BitsToDouble(long.Parse(Word(), NumberStyles.HexNumber));
        static double[] Reals() { var all = new double[Whole()]; for (int i = 0; i < all.Length; i++) all[i] = Real(); return all; }
        static List<(double, int)> Strikes()
        {
            var all = new List<(double, int)>();
            for (int n = Whole(); n > 0; n--) { double ms = Real(); all.Add((ms, Whole())); }
            return all;
        }
        static string Measured(RemoteDelay delay) => " " + delay.Measured.Length + string.Concat(delay.Measured.Select(v => " " + Bits(v)));
        static string B(bool v) => v ? "1" : "0";

        static void Main(string[] args)
        {
            output = new StreamWriter(Console.OpenStandardOutput());
            var clock = new RemoteClock();
            RemoteDelay delay = null;
            RemoteInputs inputs = null;
            RemotePlayout playout = null;
            RemoteSession session = null;
            RemoteLink link = null;
            RemoteMatch match = null;
            List<(double, int)> drum = null;
            Listened kind = null;
            Stream stream = null;
            LiveConnection<ClientMessage, ServerMessage> line = null;
            double now = 0;
            bool agreed = false;
            var play = new PlaySession();

            Member Partner(bool up) => new Member { Seat = Seat._2P, Connected = up };
            Room Playing() => new Room { MatchId = agreed ? "match" : "", Phase = agreed ? Phase.Playing : Phase.Starting };

            foreach (string text in File.ReadLines(args[0]))
            {
                words = text.Split(' ', StringSplitOptions.RemoveEmptyEntries);
                at = 0;
                string op = Word();
                Say(op);
                switch (op)
                {
                    case "C": clock = new RemoteClock(Whole()); break;
                    case "N": Say(" " + clock.NextId()); break;
                    case "S": { uint id = (uint)Whole(); clock.Sent(id, Real()); break; }
                    case "F": clock.Forget(); break;
                    case "A":
                    {
                        uint id = (uint)Whole();
                        double server = Real();
                        clock.Answered(id, server, Real());
                        Say(" " + B(clock.IsMeasured) + " " + B(clock.IsReady) + " " + Bits(clock.OffsetMs) + " " + Bits(clock.RoundTripMs) + " " + Bits(clock.ToLocal(server)));
                        break;
                    }
                    case "G":
                        line?.Dispose();
                        now = Real();
                        Ticks.Reset();
                        kind = new Listened();
                        stream = new Stream();
                        line = new LiveConnection<ClientMessage, ServerMessage>(kind, _ => stream, new ClientMessage(), new RemoteClock(), () => Volatile.Read(ref now));
                        Ticks.Wait();
                        break;
                    case "H":
                        if (kind.Silent) break;
                        stream.Push();
                        while (!line.TryTake(out _, out _)) Thread.Yield();
                        break;
                    case "W":
                        if (kind.Silent) break;
                        Volatile.Write(ref now, Real());
                        kind.Asked = false;
                        Ticks.Go(kind);
                        Say(" " + B(kind.Asked) + " " + B(kind.Silent));
                        break;
                    case "D": delay = new RemoteDelay(Reals()); Say(" " + Bits(delay.Ms)); break;
                    case "T": { double trip = Real(); delay.SetStartTrip(trip, Real()); Say(" " + Bits(delay.Ms)); break; }
                    case "B": delay.BatchArrived(Real()); Say(" " + Bits(delay.Ms)); break;
                    case "I": delay.InputArrived(Real()); break;
                    case "X": delay.Fix(); break;
                    case "Q": Say(" " + Bits(delay.LateRate) + " " + Bits(delay.FeedbackMs(0.5)) + " " + Bits(delay.FeedbackMs(0.95)) + Measured(delay)); break;
                    case "P": inputs = new RemoteInputs(); playout = new RemotePlayout(inputs, Real()); break;
                    case "a": case "e":
                    {
                        uint batch = (uint)Whole();
                        double to = Real();
                        if (op == "a") inputs.Add(batch, Strikes(), to); else inputs.End(batch, to);
                        Say(" " + inputs.LastBatch + " " + inputs.Inputs.Count + " " + B(inputs.IsWhole) + " " + Bits(inputs.CompleteMs));
                        break;
                    }
                    case "w": { double d = Real(); playout.Follow(d, Real()); Say(" " + Bits(playout.Delay)); break; }
                    case "h": Say(" " + B(playout.HasReached(Real() / 1000))); break;
                    case "f":
                    {
                        bool restored = playout.Advance(Real() / 1000, play, (ka, right) => Say(" " + B(ka) + B(right)));
                        Say(" " + B(restored) + " " + B(playout.Silent) + " " + B(playout.IsStarved) + " " + Bits(playout.JudgedTo));
                        break;
                    }
                    case "L":
                        session = new RemoteSession { Clock = clock };
                        match = new RemoteMatch();
                        link = new RemoteLink(session, 1, match, Reals());
                        drum = new List<(double, int)>();
                        agreed = false;
                        break;
                    case "s": { double server = Real(); link.Started(new StartPlay { Round = 1, MatchId = "match", StartServerMs = server }, Real()); Say(" " + Bits(link.SongZeroAt.Value)); break; }
                    case "y": { double came = Real(); session.Now = Real(); agreed = true; link.Follow(Playing(), Partner(true), came); break; }
                    case "p": { bool up = Whole() == 1; double came = Real(); session.Now = Real(); link.Follow(Playing(), Partner(up), came); break; }
                    case "z": session.IsOnline = false; link.Disconnected(); break;
                    case "r": { session.Now = Real(); double progress = Real(); drum.AddRange(Strikes()); link.Report(drum, progress); break; }
                    case "g": session.Now = Real(); link.Flush(); break;
                    case "n": session.Now = Real(); link.Finish(new PlayResult(), Real()); break;
                    case "v": link.Leave(); break;
                    case "k": link.Acknowledged("match", (uint)Whole()); break;
                    case "K": link.FinishAcknowledged("match"); break;
                    case "u": session.IsOnline = true; link.Resumed(Playing(), Partner(true), (uint)Whole()); break;
                    case "i":
                    {
                        double came = Real();
                        var batch = new InputBatch { MatchId = "match", Batch = (uint)Whole(), ProgressMs = Real() };
                        var strikes = Strikes();
                        batch.TimesMs.AddRange(strikes.Select(s => s.Item1));
                        batch.Types_ = Google.Protobuf.ByteString.CopyFrom(strikes.Select(s => (byte)s.Item2).ToArray());
                        link.Received(batch, came);
                        Say(" " + link.Partner.LastBatch + " " + link.Partner.Inputs.Count + " " + Bits(link.Partner.CompleteMs) + " " + Bits(link.Delay.Ms));
                        break;
                    }
                    case "d": session.Now = Real(); Say(" " + Bits(link.FeedbackDelay)); break;
                    case "q": Say(Measured(link.Delay) + " " + Bits(link.Delay.LateRate) + " " + Bits(link.Delay.FeedbackMs(0.95))); break;
                    default: throw new InvalidOperationException(op);
                }
                Say("\n");
            }
            output.Flush();
            Environment.Exit(0);
        }
    }
}
