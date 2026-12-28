// Relative paths are in the app's data folder.

export {};

declare global {
  interface FileStat {
    size: number;
    mtime: number;
    ctime: number;
    dir: boolean;
    file: boolean;
    hidden: boolean;
    readonly: boolean;
  }

  interface DirEntry extends FileStat {
    name: string;
  }

  interface FileFilter {
    name: string;
    // without the dot
    extensions: string[];
  }

  interface MenuItem {
    // defaults to the label
    id?: string | number;
    label?: string;
    type?: 'separator';
    checked?: boolean;
    disabled?: boolean;
    submenu?: MenuEntry[];
  }

  // "-" is a separator
  type MenuEntry = MenuItem | string;

  // colors: #RGB, #RRGGBB or #RRGGBBAA
  interface WindowControls {
    visible?: boolean;
    // CSS pixels; 0: a Windows title bar's
    height?: number;
    color?: string;
    symbolColor?: string;
  }

  interface WindowOptions {
    title?: string;
    url?: string;
    width?: number;
    height?: number;
    minWidth?: number;
    minHeight?: number;
    x?: number;
    y?: number;
    resizable?: boolean;
    frame?: boolean;
    // the minimize, maximize and close buttons of a frame: false window
    controls?: boolean | WindowControls;
    backdrop?: 'none' | 'mica' | 'acrylic' | 'transparent';
    theme?: 'system' | 'light' | 'dark';
    show?: boolean;
    maximized?: boolean;
    alwaysOnTop?: boolean;
    taskbar?: boolean;
  }

  interface YurbaNativeModules {
    app: {
      info(): Promise<{
        name: string;
        id: string;
        version: string;
        args: string[];
        dev: boolean;
        platform: 'windows';
        paths: {
          data: string;
          exe: string;
          ui?: string;
          documents: string;
          downloads: string;
          desktop: string;
          pictures: string;
          music: string;
          videos: string;
          home: string;
          temp: string;
        };
      }>;
      quit(code?: number): Promise<void>;
      openWindow(options: WindowOptions): Promise<number>;
      emit(type: string, data?: unknown): Promise<void>;
    };
    window: {
      id(): Promise<number>;
      minimize(): Promise<void>;
      maximize(): Promise<void>;
      restore(): Promise<void>;
      toggleMaximize(): Promise<boolean>;
      isMaximized(): Promise<boolean>;
      isMinimized(): Promise<boolean>;
      isFullscreen(): Promise<boolean>;
      setFullscreen(on?: boolean): Promise<void>;
      setAlwaysOnTop(on?: boolean): Promise<void>;
      // CSS pixels
      setSize(width: number, height: number): Promise<void>;
      // what the object leaves out stays as it is
      setControls(controls: boolean | WindowControls): Promise<void>;
      center(): Promise<void>;
      setTitle(title: string): Promise<void>;
      show(): Promise<void>;
      hide(): Promise<void>;
      focus(): Promise<void>;
      close(): Promise<void>;
      // X and Alt+F4 send "window:close-requested" instead; close() still closes
      preventClose(on?: boolean): Promise<void>;
    };
    fs: {
      readText(path: string): Promise<string>;
      readBytes(path: string): Promise<Uint8Array>;
      // atomic
      writeText(path: string, text: string): Promise<void>;
      writeBytes(path: string, data: ArrayBuffer | ArrayBufferView): Promise<void>;
      appendText(path: string, text: string): Promise<void>;
      exists(path: string): Promise<boolean>;
      stat(path: string): Promise<FileStat>;
      list(dir: string): Promise<DirEntry[]>;
      mkdir(path: string): Promise<void>;
      // force: no error if missing
      remove(path: string, options?: { recursive?: boolean; trash?: boolean; force?: boolean }): Promise<void>;
      rename(from: string, to: string, options?: { overwrite?: boolean }): Promise<void>;
      copy(from: string, to: string, options?: { overwrite?: boolean }): Promise<void>;
    };
    dialog: {
      // null if canceled
      open(options?: {
        title?: string;
        filters?: FileFilter[];
        multiple?: boolean;
        folder?: boolean;
        defaultPath?: string;
        buttonLabel?: string;
      }): Promise<string | string[] | null>;
      save(options?: { title?: string; filters?: FileFilter[]; defaultPath?: string; buttonLabel?: string }): Promise<string | null>;
      // -1 if closed
      message(options: string | {
        message: string;
        detail?: string;
        title?: string;
        type?: 'info' | 'warning' | 'error' | 'none';
        buttons?: string[];
        defaultButton?: number;
      }): Promise<number>;
      confirm(message: string, title?: string): Promise<boolean>;
    };
    clipboard: {
      readText(): Promise<string>;
      writeText(text: string): Promise<void>;
    };
    shell: {
      // http, https, mailto and tel only
      openExternal(url: string): Promise<void>;
      openPath(path: string): Promise<void>;
      showInFolder(path: string): Promise<void>;
    };
    store: {
      get<T = unknown>(key: string, fallback?: T): Promise<T>;
      // null removes
      set(key: string, value: unknown): Promise<void>;
      remove(key: string): Promise<void>;
      all(): Promise<Record<string, unknown>>;
      clear(): Promise<void>;
    };
    // tray:right-click comes only without a menu
    tray: {
      set(options: { tooltip?: string; menu?: MenuEntry[] }): Promise<void>;
      remove(): Promise<void>;
    };
    menu: {
      popup(items: MenuEntry[]): Promise<string | number | null>;
    };
    notification: {
      show(options: string | { title?: string; body: string }): Promise<void>;
    };
  }

  type YurbaNative = YurbaNativeModules & { [name: string]: any };

  interface YurbaEvents {
    'window:state': {
      state: 'normal' | 'maximized' | 'minimized' | 'fullscreen';
      maximized: boolean;
      minimized: boolean;
      fullscreen: boolean;
    };
    'window:close-requested': undefined;
    // x, y in CSS pixels
    'window:files-dropped': { paths: string[]; x: number; y: number };
    'tray:click': undefined;
    'tray:double-click': undefined;
    'tray:right-click': undefined;
    'tray:menu': { id: string | number };
    'notification:click': undefined;
    'app:second-instance': { args: string[]; cwd: string };
  }

  interface Yurba {
    native: YurbaNative;
    send(type: string, data?: unknown): void;
    request<T = unknown>(type: string, data?: unknown): Promise<T>;
    on<K extends keyof YurbaEvents>(type: K, fn: (data: YurbaEvents[K]) => void): void;
    on(type: string, fn: (data: any, type?: string) => void): void;
    off(type: string, fn: Function): void;
  }

  const yurba: Yurba;

  interface Window {
    yurba: Yurba;
  }
}
