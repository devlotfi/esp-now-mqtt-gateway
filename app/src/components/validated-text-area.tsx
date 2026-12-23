/* eslint-disable @typescript-eslint/no-explicit-any */
import {
  TextField,
  TextArea,
  Label,
  FieldError,
  type TextFieldProps,
  type LabelProps,
  type FieldErrorProps,
} from "@heroui/react";

interface ValidatedTextareaProps {
  formik: any;
  name: string;
  textFieldProps?: TextFieldProps;
  labelProps?: LabelProps;
  textareaProps?: React.ComponentProps<typeof TextArea>;
  fieldErrorProps?: FieldErrorProps;
}

export default function ValidatedTextarea({
  formik,
  name,
  textFieldProps,
  labelProps,
  textareaProps,
  fieldErrorProps,
}: ValidatedTextareaProps) {
  return (
    <TextField
      variant="secondary"
      fullWidth
      name={name}
      isInvalid={formik.errors[name] !== undefined && formik.touched[name]}
      {...textFieldProps}
    >
      <Label {...labelProps} />

      <TextArea
        name={name}
        value={formik.values[name]}
        onBlur={formik.handleBlur}
        onChange={formik.handleChange}
        {...textareaProps}
      />

      <FieldError {...fieldErrorProps}>{formik.errors[name]}</FieldError>
    </TextField>
  );
}
