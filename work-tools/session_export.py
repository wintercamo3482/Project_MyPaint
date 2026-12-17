"""Local export of project conversations. Standard library only; no network operations."""
import argparse
import collections
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import msvcrt
from urllib.parse import urlsplit


def key(path):
    return os.path.normcase(os.path.realpath(os.path.abspath(path)))


def inside(path, root):
    return key(path) == key(root) or key(path).startswith(key(root) + os.sep)


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


class Scrubber:
    def __init__(self, project, terms):
        profile = os.environ["USERPROFILE"]
        self.rules = []
        for value, label in ((str(project), "[PROJECT_ROOT]"), (profile, "[USER_HOME]")):
            for variant in (value, value.replace("\\", "/"), value.replace("\\", "\\\\")):
                self.rules.append((re.compile(re.escape(variant), re.I), label))
        for value in [Path(profile).name, os.environ.get("USERNAME"), os.environ.get("COMPUTERNAME"), *terms]:
            if value:
                self.rules.append((re.compile(r"(?<![a-z0-9])" + re.escape(value) + r"(?![a-z0-9])", re.I), "[REDACTED]"))
        patterns = [
            (r"(?is)-----BEGIN [^-]*PRIVATE KEY-----.*?-----END [^-]*PRIVATE KEY-----", "[REDACTED]"),
            (r"(?i)\b(?:bearer|basic)\s+[a-z0-9+/=_\-.]{8,}", "[REDACTED]"),
            (r"(?i)(?:sk-[a-z0-9_-]{12,}|gh[pousr]_[a-z0-9_]{12,}|github_pat_[a-z0-9_]+|AKIA[A-Z0-9]{16}|xox[baprs]-[\w-]+)", "[REDACTED]"),
            (r"(?i)\b(?:api[_-]?key|password|passwd|access[_-]?token|refresh[_-]?token|secret|cookie|authorization)\s*[:=]\s*[^\r\n,;}]+", "[REDACTED]"),
            (r"[\w.+-]+@[\w.-]+\.[A-Za-z]{2,}", "[EMAIL]"),
            (r"(?<!\d)(?:\+82[- .]?)?0?1[016789][- .]?\d{3,4}[- .]?\d{4}(?!\d)", "[PHONE]"),
            (r"(?<!\w)\+?\d{1,3}[- (]+\d{2,4}[- )]+\d{3,4}[- ]+\d{4}\b", "[PHONE]"),
            (r"(?i)\bS-1-5-(?:\d+-){2,}\d+", "[DEVICE]"),
            (r"(?i)(?:회사명|고객사|직장명|소속기관|실명|성명|계정명|연락처|company name|customer name|employee name)"
             r"\s*[:=]\s*[^,\r\n;|}\]]+", "[REDACTED]"),
            (r"(?i)(?<!\w)(?:[0-9A-F]{2}:){5}[0-9A-F]{2}\b", "[DEVICE]"),
            (r"(?i)\b[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\b", "[ID]"),
            (r"(?i)(?:[a-z]:[/\\]+|\\\\[^\\\s]+\\|/(?:home|Users|mnt|tmp)/)[^\r\n\"'<>\x60|]*", "[LOCAL_PATH]"),
            (r"(?i)(?:git@[\w.-]+:[^\s)>\x60]+|(?:https?|ssh|file)://[^\s)>\x60]+)", "[LINK]"),
            (r"(?<![\w/+=])[A-Za-z0-9_/+=-]{80,}(?![\w/+=])", "[DATA]"),
        ]
        self.rules += [(re.compile(pattern), label) for pattern, label in patterns]
        self.changes = 0
        markers=[str(project),profile,*terms]
        self.literal_markers=[m.casefold() for m in markers if m]
        self.remaining=re.compile(r"(?i)\b[a-z]:[\\/]|/(?:home|Users)/[^/]+/|"
                                  r"[\w.+-]+@[\w.-]+\.[a-z]{2,}|"
                                  r"\b(?:sk-[a-z0-9_-]{12,}|ghp_[a-z0-9]{12,}|github_pat_[a-z0-9_]{12,})")

    def validate(self,obj):
        if isinstance(obj,dict):
            for k,v in obj.items():
                self.validate(k)
                self.validate(v)
        elif isinstance(obj,list):
            for v in obj: self.validate(v)
        elif isinstance(obj,str):
            if self.remaining.search(obj) or any(m in obj.casefold() for m in self.literal_markers):
                raise ValueError("possible unsanitized identifier")

    def text(self, value):
        links=[]
        def public_link(match):
            url=match.group()
            try: parsed=urlsplit(url)
            except ValueError: return "[LINK]"
            allowed=parsed.hostname in {"learn.microsoft.com","support.microsoft.com","www.microsoft.com","blogs.windows.com","en.cppreference.com"}
            allowed |= parsed.hostname=="github.com" and parsed.path.startswith("/microsoft/Windows-classic-samples")
            if not allowed or parsed.username or parsed.password or parsed.query or parsed.fragment:
                self.changes+=1
                return "[LINK]"
            links.append(url)
            return "[PUBLIC-LINK-%d]" % (len(links)-1)
        value=re.sub(r"https?://[^\s)>\x60\"\\]+",public_link,value)
        for rule, replacement in self.rules:
            value, count = rule.subn(replacement, value)
            self.changes += count
        for i,url in enumerate(links):
            value=value.replace("[PUBLIC-LINK-%d]" % i,url)
        return value


PROJECT = re.compile(r"MyPaint|그림판|히스토그램|histogram|PaintModel|PaintCanvas|ai_sessions", re.I)
UNRELATED = re.compile(r"WpnUserService|ShellExperienceHost|알림\s*센터|Windows Push Notifications", re.I)
PRIVATE = "[REDACTED]"
SENSITIVE_IO=re.compile(r"rollout-|session_export|Collect-MyPaintSessions|\.codex[/\\]|session_meta|USERPROFILE|"
                        r"(?:^|\W)Env:|Get-ComputerInfo|Get-WinEvent|Get-AppxPackage|(?:HKCU|HKLM):|"
                        r"AGENTS\.md|SKILL\.md|base_instructions|encrypted_content|reasoning_content|"
                        r"<system|<developer|\.git[/\\]config|git remote|ai_sessions",re.I)
SAFE_TOOL=re.compile(r"MyPaint[/\\]|MyPaint\.(?:sln|exe|vcxproj)|\bPaint(?:Panel|Canvas|IO|Model|Project|Shell|"
                     r"Output|UI|Clipboard|Commands|ExtraCommands|Presets)\.|(?:model|codec)_test|ResourceStress|"
                     r"ResourceDialog|dumpbin",re.I)


def pseudonym(value):
    tag=hashlib.sha256(str(value).encode("utf-8")).hexdigest()[:16]
    return "[REF-"+tag.translate(str.maketrans("0123456789abcdef","abcdefghijklmnop"))+"]"


def scrub_nested(value,scrub):
    if isinstance(value,list):
        return [scrub_nested(i,scrub) for i in value]
    if isinstance(value,dict):
        return {scrub.text(k):(PRIVATE if re.search("token|secret|cookie|authorization|image_url|data_url|account|"
                                       "passthrough|encrypted|reasoning",k,re.I) else scrub_nested(v,scrub))
                for k,v in value.items()}
    if isinstance(value,str):
        if value.strip().startswith(("{","[")):
            try: parsed=json.loads(value)
            except ValueError: pass
            else: return json.dumps(scrub_nested(parsed,scrub),ensure_ascii=False,separators=(",",":"))
        return scrub.text(value)
    return value


def project_roots(root):
    roots = [root]
    top=subprocess.run(["git","-C",str(root),"rev-parse","--show-toplevel"],capture_output=True,check=False)
    if top.returncode or key(os.fsdecode(top.stdout).strip())!=key(root):
        return roots
    result = subprocess.run(["git", "-C", str(root), "worktree", "list", "--porcelain", "-z"],
                            capture_output=True, check=False)
    for field in result.stdout.split(b"\0"):
        if field.startswith(b"worktree "):
            candidate = Path(os.fsdecode(field[9:]))
            if candidate.is_dir() and candidate not in roots:
                roots.append(candidate)
    return roots


def header(path):
    with path.open("rb") as stream:
        event = json.loads(stream.readline())
    return event["payload"] if event.get("type") == "session_meta" else {}


def find_sessions(args, counts):
    roots = project_roots(args.root)
    skip = [args.dest.parent, args.root / ".work", args.root / "work-tools",args.root / "work",
            args.root / "Submission",args.root / "CandidatePackage"]
    # If destination is directly under the project, exclude that directory alone.
    if key(skip[0]) == key(args.root):
        skip[0] = args.dest
    headers = []
    for section in ("sessions", "archived_sessions"):
        base = args.source / section
        for path in sorted(base.rglob("rollout-*.jsonl")):
            try:
                meta = header(path)
            except (OSError, KeyError, UnicodeError, ValueError):
                counts["headers_to_review"] += 1
                continue
            cwd = meta.get("cwd")
            parents = {meta.get("parent_thread_id"), meta.get("forked_from_id")}
            child = meta.get("source", {})
            if isinstance(child, dict):
                spawn = child.get("subagent", {})
                if isinstance(spawn, dict) and isinstance(spawn.get("thread_spawn"), dict):
                    parents.add(spawn["thread_spawn"].get("parent_thread_id"))
            excluded = bool(cwd) and any(inside(cwd, item) for item in skip)
            matching = bool(cwd) and any(inside(cwd, item) for item in roots) and not excluded
            stamp=str(meta.get("timestamp",""))
            try: date=datetime.datetime.fromisoformat(stamp.replace("Z","+00:00")).astimezone().date().isoformat()
            except ValueError: date=stamp[:10]
            headers.append((path, Path("codex") / section / path.relative_to(base),
                            meta.get("id") or meta.get("session_id"), parents, cwd,
                            matching, excluded, date))
    related = {item[2] for item in headers if item[5] and item[2]}
    while True:
        added = {i[2] for i in headers if i[2] and not i[4] and not i[6] and related.intersection(i[3])}
        if added.issubset(related):
            break
        related.update(added)
    for path, relative, ident, parents, cwd, matching, excluded, date in headers:
        if not matching and (cwd or ident not in related):
            if not excluded and related.intersection(parents):
                counts["related_foreign_cwd_to_review"] += 1
            continue
        if (args.since and date < args.since) or (args.until and date > args.until):
            continue
        yield path, relative, False


def message_text(payload):
    blocks = payload.get("content", [])
    if not isinstance(blocks, list):
        return ""
    return "\n".join(b.get("text", "") for b in blocks if isinstance(b, dict)
                     and b.get("type") in ("input_text", "output_text", "text") and isinstance(b.get("text"), str))


def runtime_envelope(value):
    markers = re.compile(r"base_instructions|encrypted_content|reasoning_content|"
                         r"<(?:permissions instructions|environment_context|system-reminder|skills_instructions|"
                         r"multi_agent_role|subagent_notification|developer|system|analysis)(?:[ >])|"
                         r"another language model started to solve|summary of (?:the )?previous conversation|"
                         r"messages in analysis|private reasoning|you are a coding agent", re.I)
    return bool(markers.search(value) or value.lstrip().startswith(('[{"type":', '[{"role":')))


def local_event(event, state, scrub, counts):
    kind = event.get("type", "")
    payload = event.get("payload") or {}
    if not isinstance(payload, dict):
        payload = {}
    subtype = payload.get("type")
    role = payload.get("role")
    out = {k: event[k] for k in ("timestamp", "type") if k in event}
    body = {"type": subtype} if isinstance(subtype, str) else {}
    if kind == "session_meta":
        body.update(cwd="[PROJECT_ROOT]",timestamp=payload.get("timestamp"))
        for field in ("id","session_id","parent_thread_id","forked_from_id"):
            if payload.get(field): body[field]=pseudonym(payload[field])
    elif kind == "response_item" and subtype == "message" and role in ("user", "assistant"):
        value = message_text(payload)
        phase = payload.get("phase")
        synthetic = runtime_envelope(value) or any(marker in value for marker in
                        ("<environment_context>", "<permissions instructions>", "<system-reminder>",
                         "<subagent_notification>", "<INSTRUCTIONS>", "You are a coding agent"))
        if role == "user" and not synthetic:
            if UNRELATED.search(value):
                state["on"] = False
            elif PROJECT.search(value):
                state["on"] = True
        allowed = state["on"] and not synthetic and not UNRELATED.search(value)
        allowed &= role == "user" or phase in ("final_answer", "commentary")
        body["role"] = role
        if phase in ("final_answer", "commentary"):
            body["phase"] = phase
        body["content"] = []
        for block in payload.get("content", []):
            if not isinstance(block, dict):
                continue
            typ = block.get("type")
            if typ in ("input_text", "output_text", "text") and isinstance(block.get("text"), str):
                body["content"].append({"type": typ, "text": scrub.text(block["text"]) if allowed else PRIVATE})
            else:
                body["content"].append({"type": "redacted", "text": PRIVATE})
        counts["public_message_rows" if allowed else "masked_rows"] += 1
    elif kind == "event_msg" and subtype in ("user_message", "agent_message", "task_complete"):
        field = "last_agent_message" if subtype == "task_complete" else "message"
        value = payload.get(field)
        if isinstance(value, str) and state["on"] and not runtime_envelope(value) and not UNRELATED.search(value) and (
                subtype != "agent_message" or payload.get("phase") in ("final_answer", "commentary")):
            body[field] = scrub.text(value)
        else:
            body[field] = PRIVATE
            counts["masked_rows"] += 1
    elif kind=="response_item" and subtype in ("function_call","custom_tool_call"):
        name=str(payload.get("name",""))
        field="input" if subtype=="custom_tool_call" else "arguments"
        raw=payload.get(field,"")
        value=raw if isinstance(raw,str) else json.dumps(raw,ensure_ascii=False)
        keep=bool(state["on"] and not runtime_envelope(value) and not UNRELATED.search(value) and not SENSITIVE_IO.search(value)
                  and (SAFE_TOOL.search(value) or name in ("spawn_agent","send_message","followup_task")))
        if payload.get("call_id"):
            state["calls"][payload["call_id"]]=keep
        body["name"]=scrub.text(name)
        body[field]=scrub_nested(raw,scrub) if keep else PRIVATE
        counts["public_tool_rows" if keep else "masked_rows"]+=1
    elif kind=="response_item" and subtype in ("function_call_output","custom_tool_call_output"):
        raw=payload.get("output")
        text_blocks=raw if isinstance(raw,list) else [{"type":"input_text","text":raw}]
        allowed=state["calls"].get(payload.get("call_id"),False)
        def clean_block(block):
            if not isinstance(block,dict) or block.get("type") not in ("text","input_text","output_text"):
                return {"type":"redacted","text":PRIVATE}
            value=block.get("text","")
            if not isinstance(value,str) or runtime_envelope(value) or SENSITIVE_IO.search(value) or UNRELATED.search(value):
                return {"type":block["type"],"text":PRIVATE}
            return {"type":block["type"],"text":scrub_nested(value,scrub)}
        cleaned=[clean_block(b) for b in text_blocks] if allowed else [{"type":"redacted","text":PRIVATE}]
        body["output"]=cleaned if isinstance(raw,list) else cleaned[0]["text"]
        counts["public_tool_rows" if any(b["text"]!=PRIVATE for b in cleaned) else "masked_rows"]+=1
    else:
        # Unknown events and non-public runtime details keep their envelope and ordinal.
        body["redacted"] = PRIVATE
        counts["masked_rows"] += 1
    for field in ("id","call_id","thread_id","turn_id"):
        if payload.get(field): body[field]=pseudonym(payload[field])
    out["payload"] = body
    return out


def web_event(event, scrub):
    if event.get("role") not in ("user", "assistant") or not isinstance(event.get("content"), str):
        raise ValueError("unrecognized web export")
    out = {"role": event["role"], "content": scrub.text(event["content"])}
    if isinstance(event.get("sequence"), int):
        out["sequence"] = event["sequence"]
    if "attachments" in event:
        out["attachments"] = [PRIVATE]
    if "sources" in event:
        out["sources"] = [scrub.text(s) if isinstance(s,str) else PRIVATE for s in event["sources"]]
    return out


def export_file(source, target, web, scrub, counts, previous):
    if target.is_symlink() or (target.exists() and digest(target) != previous):
        raise ValueError("destination collision or locally modified export")
    target.parent.mkdir(parents=True, exist_ok=True)
    state = {"on": True,"calls":{}}
    count = 0
    with source.open("rb") as inp, tempfile.NamedTemporaryFile(
            "w", encoding="utf-8", newline="\n", dir=target.parent, delete=False) as tmp:
        temporary = Path(tmp.name)
        boundary = os.fstat(inp.fileno()).st_size
        try:
            while inp.tell() < boundary:
                line = inp.readline(boundary - inp.tell())
                if not line:
                    raise ValueError("input shortened during export")
                event = json.loads(line.decode("utf-8-sig" if count == 0 else "utf-8"))
                if not isinstance(event, dict):
                    raise ValueError("non-object JSONL entry")
                out = web_event(event, scrub) if web else local_event(event, state, scrub, counts)
                tmp.write(json.dumps(out, ensure_ascii=True, separators=(",", ":")) + "\n")
                count += 1
            if count == 0:
                raise ValueError("empty source")
        except Exception:
            tmp.close()
            temporary.unlink()
            raise
    try:
        with temporary.open(encoding="utf-8") as check:
            verified=0
            for line in check:
                obj=json.loads(line)
                if not isinstance(obj,dict): raise ValueError("non-object in export")
                scrub.validate(obj)
                verified+=1
        if verified != count:
            raise ValueError("row count mismatch")
        os.replace(temporary, target)
    finally:
        if temporary.exists():
            temporary.unlink()
    counts["verified_rows"] += count
    counts["source_rows_for_verified_files"] += count
    counts["web_files" if web else target.parts[target.parts.index("codex")+1] + "_files"] += 1
    return digest(target)


def main():
    parser = argparse.ArgumentParser()
    for name in ("root", "dest", "source"):
        parser.add_argument("--" + name, required=True, type=Path)
    for name in ("since", "until"):
        parser.add_argument("--" + name, type=lambda s: datetime.date.fromisoformat(s).isoformat())
    parser.add_argument("--term", action="append", default=[])
    args = parser.parse_args()
    args.root = args.root.resolve()
    args.dest = args.dest.resolve()
    if not inside(args.dest, args.root) or args.dest == args.root or inside(args.dest, args.source):
        parser.error("use a separate destination folder inside the project")
    work = args.root / ".work"
    work.mkdir(exist_ok=True)
    manifest = work / ("export-" + hashlib.sha256(key(args.dest).encode()).hexdigest()[:12] + ".json")
    with manifest.with_suffix(".lock").open("a+b") as lock:
        if not lock.tell():
            lock.write(b"0")
            lock.flush()
        lock.seek(0)
        try: msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:
            print("Another collection is running for this destination.")
            return True
        try: return collect(args,manifest)
        finally:
            lock.seek(0)
            msvcrt.locking(lock.fileno(),msvcrt.LK_UNLCK,1)


def cumulative_web(source_dir, counts):
    """Validate the lineage before replacing the one canonical submission copy."""
    versions = []
    for web in sorted(source_dir.glob("*.jsonl")):
        match = re.fullmatch(r"MyPaint_ChatGPT(?:_v([1-9][0-9]*))?\.jsonl", web.name)
        if not match or web.is_symlink():
            counts["unclassified_web_files"] += 1
            continue
        versions.append((int(match[1] or 1), web))
    previous = []
    chosen = None
    last_version = 0
    for version, path in sorted(versions):
        rows = [json.loads(line) for line in path.read_text(encoding="utf-8-sig").splitlines()]
        if version == last_version or not rows or len(rows) < len(previous):
            raise ValueError("invalid cumulative web version")
        for index, row in enumerate(rows, 1):
            if (not isinstance(row,dict) or row.get("sequence") != index or
                    row.get("role") not in ("user","assistant") or not isinstance(row.get("content"),str)):
                raise ValueError("missing web turn or invalid message")
        for a,b in zip(previous,rows):
            if a == b:
                continue
            # The supplied v2 restores sources and expands the prior final answer.
            # Both exact reviewed texts and the original attachment must match.
            def fingerprint(row):
                return hashlib.sha256(row["content"].encode("utf-8")).hexdigest()
            if not (version == 2 and a["sequence"] == 6 and a["role"] == b["role"] == "assistant" and
                    a.get("attachments") == b.get("attachments") and
                    fingerprint(a) == "0e1c58dab54544fcf689b0d3e953fe87573066f97d951fc00dd206e9cd7f8891" and
                    fingerprint(b) == "a87631cf19c3ca6334181b821411643df988ccfa78936a2b5e206d3735404b46"):
                raise ValueError("cumulative web history does not match")
            counts["reviewed_expanded_web_rows"] += 1
        previous, chosen, last_version = rows, path, version
    counts["superseded_cumulative_web_files"] += max(0,len(versions)-1)
    counts["canonical_web_rows"] += len(previous)
    return chosen


def collect(args,manifest):
    owned = json.loads(manifest.read_text()) if manifest.exists() else {}
    counts = collections.Counter()
    scrub = Scrubber(args.root, args.term)
    candidates = list(find_sessions(args, counts))
    source_dir = args.root / "ai_sessions"
    try:
        web = cumulative_web(source_dir, counts)
        if web:
            candidates.append((web, Path("gpt/MyPaint_ChatGPT.jsonl"), True))
    except (ValueError, OSError, TypeError):
        counts["pending_files"] += 1
        counts["pending_cumulative_web"] += 1
    for service in ("gpt","claude"):
        incoming=source_dir/service
        if inside(incoming,args.dest):
            continue
        for web in sorted(incoming.glob("*.jsonl")):
            if not web.is_symlink():
                candidates.append((web,Path(service)/web.name,True))
    seen={}
    destinations={}
    for source, relative, web in candidates:
        rel = relative.as_posix()
        target = args.dest / relative
        try:
            if not inside(target, args.dest) or key(source) == key(target):
                raise ValueError("invalid destination")
            if rel in destinations:
                if digest(source)==digest(destinations[rel]):
                    counts["identical_duplicate_sources"]+=1
                    continue
                raise ValueError("two distinct inputs for one destination")
            destinations[rel]=source
            if not web and source.name in seen:
                if digest(seen[source.name])==digest(source):
                    counts["identical_duplicate_sources"]+=1
                    continue
                counts["same_name_distinct_sources"]+=1
            seen[source.name]=source
            owned[rel] = export_file(source, target, web, scrub, counts, owned.get(rel))
        except (ValueError, OSError, TypeError, RecursionError) as failure:
            counts["pending_files"] += 1
            counts["pending_"+type(failure).__name__]+=1
    counts["matching_files"] = len(candidates)
    counts["text_replacements"] = scrub.changes
    # When the runtime moves a finished rollout to archived_sessions, retire only the
    # former exporter-owned copy. A locally modified destination is left for review.
    if not args.since and not args.until:
        active={r.as_posix() for _,r,_ in candidates}
        for rel in list(owned):
            if rel in active or Path(rel).name not in seen:
                continue
            stale=args.dest/rel
            if inside(stale,args.dest) and stale.is_file() and digest(stale)==owned[rel]:
                stale.unlink()
                del owned[rel]
                counts["retired_moved_copies"]+=1
    for field in ("sessions_files","archived_sessions_files","web_files","identical_duplicate_sources",
                  "pending_files","headers_to_review","related_foreign_cwd_to_review"):
        counts[field]+=0
    temp = manifest.with_suffix(".tmp")
    temp.write_text(json.dumps(owned, indent=1))
    os.replace(temp, manifest)
    print(json.dumps(dict(counts), sort_keys=True))
    return bool(counts["pending_files"])


if __name__ == "__main__":
    raise SystemExit(main())
